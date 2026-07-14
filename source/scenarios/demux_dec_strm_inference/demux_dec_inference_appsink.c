/*
 * demux_dec_inference_appsink.c
 *
 * History:
 *    12/05/2023 - [Zhi He] created file
 *
 * Copyright (C) 2023 Ambarella International LP
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin St, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#include "stdlib.h"
#include "stdio.h"
#include "string.h"

#include <gst/gst.h>
#include <gst/video/video.h>

#include "amba_gst_helper_if.h"

static gboolean verbose = FALSE;

typedef struct {
    // from app callback
    f_app_sink_callback_t f_app_sink_callback;
    void * p_app_sink_callback_ctx;

    // pipeline
    GstElement * pipeline;

    // file source
    GstElement * file_input;
    GstElement * demuxer;
    GstElement * demuxer_queue;
    GstElement * codec_parser;
    GstElement * decoder;

    // video convert and video scale
    // optional for amba inference approach
    GstElement * videoconvert;
    GstElement * videoconvert_capsfilter;
    GstElement * videoconvert_queue;
    GstElement * videoscale;
    GstElement * videoscale_capsfilter;
    GstElement * videoscale_queue;

    // amba mlinference
    GstElement * nn_inference;

    // nnstreamer
    GstElement * tensor_converter;
    GstElement * tensor_filter_cvflow;
    GstElement * tensor_decoder;

    // app sink
    GstElement * app_queue;
    GstElement * app_sink;
    //for debug
    GstElement * fake_sink;

    GstBus * bus;

    GMainLoop * main_loop;

    gulong deep_notify_id;
} pipeline_demux_dec_inference_ctx_t;

// output sample callback
static GstFlowReturn output_sample_callback(GstElement * p_sink,
    pipeline_demux_dec_inference_ctx_t * thiz)
{
    GstSample * p_sample = NULL;
    GstMapInfo map;

    // get sample
    g_signal_emit_by_name(p_sink, "pull-sample", &p_sample);
    if (p_sample) {

        // map
        gst_buffer_map(gst_sample_get_buffer(p_sample), &map, GST_MAP_READ);

        // invoke app callback here
        thiz->f_app_sink_callback(thiz->p_app_sink_callback_ctx,
            ((nn_result_t *) map.data)->detections,  ((nn_result_t *) map.data)->valid_det_count,
            NULL, 0, 0);

        // unmap
        gst_buffer_unmap(gst_sample_get_buffer(p_sample), &map);

        gst_sample_unref(p_sample);
        return GST_FLOW_OK;
    }

    return GST_FLOW_ERROR;
}

// error callback
static void error_callback(GstBus * bus, GstMessage * msg,
    pipeline_demux_dec_inference_ctx_t * thiz)
{
    (void)bus;  // unused parameter
    GError * err;
    gchar * debug_info;

    // print error log
    gst_message_parse_error(msg, &err, &debug_info);
    g_printerr("error from element %s: %s\n", GST_OBJECT_NAME (msg->src), err->message);
    g_printerr("debug info: %s\n", debug_info ? debug_info : "none");
    g_clear_error(&err);
    g_free(debug_info);

    // exit loop
    printf("send 'exit loop' ...\n");
    g_main_loop_quit(thiz->main_loop);
    printf("send 'exit loop' done\n");
}

//add this for dynamic link demuxer and downstream
static void on_pad_added(GstElement *element,
                         GstPad *pad,
                         gpointer data)
{
    (void)element;
    GstPad *sinkpad;
    GstElement *decoder = (GstElement *)data;

    g_print("Dynamic pad created, linking demuxer and downstream\n");
    sinkpad = gst_element_get_static_pad(decoder, "sink");
    gst_pad_link(pad, sinkpad);
    gst_object_unref(sinkpad);
}

static int __create_gst_pipeline_demux_dec_inference_ambagst(
    pipeline_demux_dec_inference_params_t * p_param,
    pipeline_demux_dec_inference_ctx_t * thiz)
{
    //GstVideoInfo video_info_0;
    GstCaps *video_caps_0;

    //GstVideoInfo video_info_1;
    GstCaps *video_caps_1;

    gboolean ret_bool;

    // create elements
    thiz->file_input = gst_element_factory_make("file_input", "file_input");

    //thiz->demuxer = gst_element_factory_make("qtdemux", "demuxer");
    //thiz->demuxer_queue = gst_element_factory_make("queue", "demuxer_queue");
    //thiz->codec_parser = gst_element_factory_make("h264parse", "codec_parser");
    //thiz->decoder = gst_element_factory_make("avdec_h264", "decoder");

    thiz->demuxer = gst_element_factory_make(p_param->demuxer_element_name, "demuxer");
    thiz->demuxer_queue = gst_element_factory_make("queue", "demuxer_queue");
    thiz->codec_parser = gst_element_factory_make(p_param->codec_parser_element_name,
        "codec_parser");
    thiz->decoder = gst_element_factory_make(p_param->decoder_element_name, "decoder");

    if (p_param->use_video_scale_convert_elements) {
        thiz->videoconvert = gst_element_factory_make("videoconvert", "videoconvert");
        thiz->videoconvert_capsfilter = gst_element_factory_make ("capsfilter", "videoconvert_capsfilter");
        thiz->videoconvert_queue = gst_element_factory_make("queue", "videoconvert_queue");
        thiz->videoscale = gst_element_factory_make("videoscale", "videoscale");
        thiz->videoscale_capsfilter = gst_element_factory_make ("capsfilter", "videoscale_capsfilter");
        thiz->videoscale_queue = gst_element_factory_make("queue", "videoscale_queue");
    }

    thiz->nn_inference = gst_element_factory_make("mlinference", "nn_inference");
    thiz->app_queue = gst_element_factory_make("queue", "app_queue");
    thiz->app_sink = gst_element_factory_make("appsink", "app_sink");

    // create pipeline
    thiz->pipeline = gst_pipeline_new("demux-dec-inference-pipeline");

    if (!p_param->use_video_scale_convert_elements) {
        if ((!thiz->file_input)
            || (!thiz->demuxer)
            || (!thiz->demuxer_queue)
            || (!thiz->codec_parser)
            || (!thiz->decoder)
            || (!thiz->nn_inference)
            || (!thiz->app_queue)
            || (!thiz->app_sink)
            || (!thiz->pipeline)) {
            printf("create elements or create pipeline failed\n");
            return (-1);
        }
    } else {
        if ((!thiz->file_input)
            || (!thiz->demuxer)
            || (!thiz->demuxer_queue)
            || (!thiz->codec_parser)
            || (!thiz->decoder)
            || (!thiz->videoconvert)
            || (!thiz->videoconvert_queue)
            || (!thiz->videoscale)
            || (!thiz->videoscale_queue)
            || (!thiz->nn_inference)
            || (!thiz->app_queue)
            || (!thiz->app_sink)
            || (!thiz->pipeline)) {
            printf("create elements or create pipeline failed\n");
            return (-1);
        }
    }

    //set parameters for file input
    g_object_set(thiz->file_input, "location", p_param->media_file_name, NULL);

    if (p_param->use_video_scale_convert_elements) {
        // set video caps for video convert
        video_caps_0 = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBP", NULL);
        g_object_set(thiz->videoconvert_capsfilter, "caps", video_caps_0, NULL);

        // set video caps for videoscale
        video_caps_1 = gst_caps_new_simple("video/x-raw",
                                           "format", G_TYPE_STRING, "RGBP",
                                           "width", G_TYPE_INT, p_param->scaled_width,
                                           "height", G_TYPE_INT, p_param->scaled_height,
                                           NULL);
        g_object_set(thiz->videoscale_capsfilter, "caps", video_caps_1, NULL);
    }

    // set app sink callback
    g_object_set(thiz->app_sink, "emit-signals", TRUE, NULL);
    g_signal_connect(thiz->app_sink, "new-sample",
        G_CALLBACK(output_sample_callback), thiz);

    g_object_set(thiz->app_sink, "sync", FALSE, NULL);

    // link elements
    if (!p_param->use_video_scale_convert_elements) {
        gst_bin_add_many(GST_BIN(thiz->pipeline),
            thiz->file_input,
            thiz->demuxer, thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->nn_inference,
            thiz->app_queue, thiz->app_sink,
            NULL);
        //link filesrc and demuxer first
        gst_element_link(thiz->file_input, thiz->demuxer);
        //then link others
        ret_bool = gst_element_link_many(
            thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->nn_inference,
            thiz->app_queue, thiz->app_sink,
            NULL);
        if (!ret_bool) {
            printf("link elements failed\n");
            return (-2);
        }
        //add callback to dynamic link demuxer and its downstream
        g_signal_connect(thiz->demuxer, "pad-added", G_CALLBACK(on_pad_added), thiz->demuxer_queue);
    }
    else {
        gst_bin_add_many(GST_BIN(thiz->pipeline),
            thiz->file_input,
            thiz->demuxer, thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->videoconvert, thiz->videoconvert_queue,
            thiz->videoscale, thiz->videoscale_queue,
            thiz->nn_inference,
            thiz->app_queue, thiz->app_sink,
            NULL);

        gst_element_link(thiz->file_input, thiz->demuxer);
        ret_bool = gst_element_link_many(
            thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->videoconvert, thiz->videoconvert_queue,
            thiz->videoscale, thiz->videoscale_queue,
            thiz->nn_inference,
            thiz->app_queue, thiz->app_sink,
            NULL);
        if (!ret_bool) {
            printf("link elements failed\n");
            return (-2);
        }
        g_signal_connect(thiz->demuxer, "pad-added", G_CALLBACK(on_pad_added), thiz->demuxer_queue);
    }

    // message bus
    thiz->bus = gst_element_get_bus(thiz->pipeline);
    gst_bus_add_signal_watch(thiz->bus);
    g_signal_connect(G_OBJECT(thiz->bus), "message::error",
        (GCallback) error_callback, thiz);

    // Output status information and property notifications
    if (verbose) {
      thiz->deep_notify_id =
          gst_element_add_property_deep_notify_watch (thiz->pipeline, NULL, TRUE);
    }

    return 0;
}

static int __create_gst_pipeline_demux_dec_inference_nnstreamer(
    pipeline_demux_dec_inference_params_t * p_param,
    pipeline_demux_dec_inference_ctx_t * thiz)
{
    //GstVideoInfo video_info_0;
    GstCaps *video_caps_0;

    //GstVideoInfo video_info_1;
    GstCaps *video_caps_1;

    gboolean ret_bool;

    // create elements
    thiz->file_input = gst_element_factory_make("filesrc", "file_input");

    //thiz->demuxer = gst_element_factory_make("qtdemux", "demuxer");
    //thiz->demuxer_queue = gst_element_factory_make("queue", "demuxer_queue");
    //thiz->codec_parser = gst_element_factory_make("h264parse", "codec_parser");
    //thiz->decoder = gst_element_factory_make("avdec_h264", "decoder");

    thiz->demuxer = gst_element_factory_make(p_param->demuxer_element_name, "demuxer");
    thiz->demuxer_queue = gst_element_factory_make("queue", "demuxer_queue");
    thiz->codec_parser = gst_element_factory_make(p_param->codec_parser_element_name,
        "codec_parser");
    thiz->decoder = gst_element_factory_make(p_param->decoder_element_name, "decoder");

    if (p_param->use_video_scale_convert_elements) {
        thiz->videoconvert = gst_element_factory_make("videoconvert", "videoconvert");
        thiz->videoconvert_capsfilter = gst_element_factory_make ("capsfilter", "videoconvert_capsfilter");
        thiz->videoconvert_queue = gst_element_factory_make("queue", "videoconvert_queue");
        thiz->videoscale = gst_element_factory_make("videoscale", "videoscale");
        thiz->videoscale_capsfilter = gst_element_factory_make ("capsfilter", "videoscale_capsfilter");
        thiz->videoscale_queue = gst_element_factory_make("queue", "videoscale_queue");
    }

    thiz->tensor_converter = gst_element_factory_make("tensor_converter", "tensor_converter");
    thiz->tensor_filter_cvflow = gst_element_factory_make("tensor_filter", "tensor_filter_cvflow");
    thiz->tensor_decoder = gst_element_factory_make("tensor_decoder",
        "tensor_decoder");
    thiz->app_queue = gst_element_factory_make("queue", "app_queue");
    thiz->app_sink = gst_element_factory_make("appsink", "app_sink");

    //thiz->fake_sink = gst_element_factory_make("fakesink", "fake_sink");

    // create pipeline
    thiz->pipeline = gst_pipeline_new("demux-dec-inference-pipeline");

    if (!p_param->use_video_scale_convert_elements) {
        if ((!thiz->file_input)
            || (!thiz->demuxer)
            || (!thiz->demuxer_queue)
            || (!thiz->codec_parser)
            || (!thiz->decoder)
            || (!thiz->tensor_converter)
            || (!thiz->tensor_filter_cvflow)
            || (!thiz->tensor_decoder)
            || (!thiz->app_queue)
            || (!thiz->app_sink)
            || (!thiz->pipeline)) {
            printf("create elements or create pipeline failed\n");
            return (-1);
        }
    } else {
        if ((!thiz->file_input)
            || (!thiz->demuxer)
            || (!thiz->demuxer_queue)
            || (!thiz->codec_parser)
            || (!thiz->decoder)
            || (!thiz->videoconvert)
            || (!thiz->videoconvert_capsfilter)
            || (!thiz->videoconvert_queue)
            || (!thiz->videoscale)
            || (!thiz->videoscale_capsfilter)
            || (!thiz->videoscale_queue)
            || (!thiz->tensor_converter)
            || (!thiz->tensor_filter_cvflow)
            || (!thiz->tensor_decoder)
            || (!thiz->app_queue)
            || (!thiz->app_sink)
            || (!thiz->pipeline)) {
            printf("create elements or create pipeline failed\n");
            return (-1);
        }
    }
    //log error
    //gst_debug_set_default_threshold(1);

    //set parameters for ambacam_src
    g_object_set(thiz->file_input, "location", p_param->media_file_name, NULL);

    if (p_param->use_video_scale_convert_elements) {
        // set video caps for video convert
        //gst_video_info_set_format(&video_info_0, GST_VIDEO_FORMAT_RGBP, 0, 0);
        // video_caps_0 = gst_video_info_to_caps(&video_info_0);
        video_caps_0 = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBP", NULL);
        g_object_set(thiz->videoconvert_capsfilter, "caps", video_caps_0, NULL);

        // set video caps for videoscale
        //gst_video_info_set_format(&video_info_1, GST_VIDEO_FORMAT_RGBP,
        //                          p_param->scaled_width, p_param->scaled_height);
        // video_caps_1 = gst_video_info_to_caps(&video_info_1);
        video_caps_1 = gst_caps_new_simple("video/x-raw",
                                           "format", G_TYPE_STRING, "RGBP",
                                           "width", G_TYPE_INT, p_param->scaled_width,
                                           "height", G_TYPE_INT, p_param->scaled_height,
                                           NULL);
        g_object_set(thiz->videoscale_capsfilter, "caps", video_caps_1, NULL);
    }

    // set parameters for tensor filter
    g_object_set(thiz->tensor_filter_cvflow,
        "framework", "amba_cvflow",
        "model", p_param->nn_model_path,
        "custom", p_param->tensor_filter_custom_value,
        NULL);

    // set parameters for tensor decoder
    // bounding_boxes_ori will output bbox to memory
    // option1 specifies the post-processing type
    // option2 specifies the label of class name
    // option4 specifies the output resolution
    // option5 specifies the input resolution
    g_object_set(thiz->tensor_decoder,
        "mode", p_param->tensor_decoder_mode_value,
        "option1", p_param->tensor_decoder_option1_value,
        "option2", p_param->nn_model_label_path,
        "option4", p_param->tensor_decoder_option4_value,
        "option5", p_param->tensor_decoder_option5_value,
        NULL);

    // set app sink callback
    g_object_set(thiz->app_sink, "emit-signals", TRUE, NULL);
    g_signal_connect(thiz->app_sink, "new-sample",
        G_CALLBACK(output_sample_callback), thiz);

    g_object_set(thiz->app_sink, "sync", FALSE, NULL);

    // link elements
    if (!p_param->use_video_scale_convert_elements) {
        gst_bin_add_many(GST_BIN(thiz->pipeline),
            thiz->file_input,
            thiz->demuxer, thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->tensor_converter, thiz->tensor_filter_cvflow,
            thiz->tensor_decoder,
            thiz->app_queue, thiz->app_sink,
            NULL);

        gst_element_link(thiz->file_input, thiz->demuxer);
        ret_bool = gst_element_link_many(
            thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->tensor_converter, thiz->tensor_filter_cvflow,
            thiz->tensor_decoder,
            thiz->app_queue, thiz->app_sink,
            NULL);
        if (!ret_bool) {
            printf("link elements failed\n");
            return (-2);
        }
        g_signal_connect(thiz->demuxer, "pad-added", G_CALLBACK(on_pad_added), thiz->demuxer_queue);
    }
    else
    {
        gst_bin_add_many(GST_BIN(thiz->pipeline),
                         thiz->file_input,
                         thiz->demuxer, thiz->demuxer_queue,
                         thiz->codec_parser, thiz->decoder,
                         thiz->videoconvert, thiz->videoconvert_capsfilter, thiz->videoconvert_queue,
                         thiz->videoscale, thiz->videoscale_capsfilter, thiz->videoscale_queue,
                         thiz->tensor_converter, thiz->tensor_filter_cvflow,
                         thiz->tensor_decoder,
                         thiz->app_queue, thiz->app_sink,
                         NULL);

        gst_element_link(thiz->file_input, thiz->demuxer);
        ret_bool = gst_element_link_many(
            thiz->demuxer_queue,
            thiz->codec_parser, thiz->decoder,
            thiz->videoconvert, thiz->videoconvert_capsfilter, thiz->videoconvert_queue,
            thiz->videoscale, thiz->videoscale_capsfilter, thiz->videoscale_queue,
            thiz->tensor_converter, thiz->tensor_filter_cvflow,
            thiz->tensor_decoder,
            thiz->app_queue, thiz->app_sink,
            NULL);
        if (!ret_bool)
        {
            printf("link elements failed\n");
            return (-2);
        }
        g_signal_connect(thiz->demuxer, "pad-added", G_CALLBACK(on_pad_added), thiz->demuxer_queue);
    }

    // message bus
    thiz->bus = gst_element_get_bus(thiz->pipeline);
    gst_bus_add_signal_watch(thiz->bus);
    g_signal_connect(G_OBJECT(thiz->bus), "message::error",
        (GCallback) error_callback, thiz);

    // Output status information and property notifications
    if (verbose) {
      thiz->deep_notify_id =
          gst_element_add_property_deep_notify_watch (thiz->pipeline, NULL, TRUE);
    }

    return 0;
}


void * create_gst_pipeline_demux_dec_inference(
    pipeline_demux_dec_inference_params_t * p_param)
{
    pipeline_demux_dec_inference_ctx_t * thiz = NULL;
    int ret = 0;

    // basic parameters check
    if (!p_param) {
        printf("error: null p_param\n");
        return NULL;
    }

    if (!p_param->nn_model_path) {
        printf("warning: null nn model path\n");
    }

    if (!p_param->nn_model_label_path) {
        printf("warning: null nn model label path\n");
    }

    if ((!p_param->scaled_width) || (!p_param->scaled_height)) {
        p_param->scaled_width = 416;
        p_param->scaled_height = 416;
        printf("warning: scaled width height not specified, use %dx%d as default\n",
            p_param->scaled_width, p_param->scaled_height);
    }

    // allocate thiz
    thiz = (pipeline_demux_dec_inference_ctx_t *)
        malloc(sizeof(pipeline_demux_dec_inference_ctx_t));
    if (!thiz) {
        printf("create context failed\n");
        return NULL;
    }
    memset(thiz, 0x0, sizeof(*thiz));

    // save callback context
    thiz->f_app_sink_callback = p_param->f_app_sink_callback;
    thiz->p_app_sink_callback_ctx = p_param->p_app_sink_callback_ctx;

    //set loglevel
    if (!gst_debug_is_active()) {
        gst_debug_set_active(TRUE);
        gst_debug_set_default_threshold(GST_LEVEL_WARNING);
    }

    // initialize gstreamer
    gst_init (&p_param->param_argc, &p_param->param_argv);

    if (!p_param->use_nnstreamer) {
        ret = __create_gst_pipeline_demux_dec_inference_ambagst(p_param, thiz);
    } else {
        ret = __create_gst_pipeline_demux_dec_inference_nnstreamer(p_param, thiz);
    }

    if (ret) {
        printf("__create_gst_pipeline_demux_dec_inference_xxx failed\n");
        if (thiz->pipeline) {
            gst_element_set_state(thiz->pipeline, GST_STATE_NULL);
            gst_object_unref(thiz->pipeline);
            thiz->pipeline = NULL;
        }

        free(thiz);
        thiz = NULL;
    }

    return thiz;
}

int run_gst_pipeline_demux_dec_inference(
    void * p_ctx)
{
    pipeline_demux_dec_inference_ctx_t * thiz =
        (pipeline_demux_dec_inference_ctx_t *) p_ctx;

    if (!thiz) {
        printf("null params\n");
        return (-1);
    }

    // start pipeline
    gst_element_set_state(thiz->pipeline, GST_STATE_PLAYING);

    // loop
    thiz->main_loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(thiz->main_loop);

    return 0;
}

int quit_gst_pipeline_demux_dec_inference(
    void * p_ctx)
{
    pipeline_demux_dec_inference_ctx_t * thiz = (pipeline_demux_dec_inference_ctx_t *) p_ctx;

    if (!thiz) {
        printf("error: null params\n");
        return (-1);
    }

    // trigger exit
    if (thiz->main_loop) {
        g_main_loop_quit(thiz->main_loop);
        thiz->main_loop = NULL;
    }

    return 0;
}


void destroy_gst_pipeline_demux_dec_inference(
    void * p_ctx)
{
    pipeline_demux_dec_inference_ctx_t * thiz =
        (pipeline_demux_dec_inference_ctx_t *) p_ctx;

    if (!thiz) {
        printf("error: null params\n");
        return;
    }

    if (thiz->pipeline) {
        if (thiz->deep_notify_id != 0) {
            g_signal_handler_disconnect (thiz->pipeline, thiz->deep_notify_id);
        }
        gst_object_unref(thiz->bus);

        gst_element_set_state(thiz->pipeline, GST_STATE_NULL);
        gst_object_unref(thiz->pipeline);
        thiz->pipeline = NULL;
    }

    free(thiz);
    thiz = NULL;

}


