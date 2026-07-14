/*
 * uri_dec_inference_appsink.c
 *
 * History:
 *    2025/12/23 - [Yang Yu] created file
 *
 * Copyright (C) 2025 Ambarella International LP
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
    // app callback
    f_app_sink_callback_t f_app_sink_callback;
    void * p_app_sink_callback_ctx;

    // source settings for on_source_setup callback
    const char * source_settings;

    // pipeline (created by gst_parse_launch)
    GstElement * pipeline;

    // app sink (obtained from pipeline by name)
    GstElement * app_sink;

    // message bus
    GstBus * bus;

    // main loop
    GMainLoop * main_loop;

    // deep notify for verbose mode
    gulong deep_notify_id;
} pipeline_uri_dec_inference_ctx_t;

// output sample callback
static GstFlowReturn output_sample_callback(GstElement * p_sink,
    pipeline_uri_dec_inference_ctx_t * thiz)
{
    GstSample * p_sample = NULL;

    // get sample
    g_signal_emit_by_name(p_sink, "pull-sample", &p_sample);
    if (!p_sample) {
        return GST_FLOW_ERROR;
    }

    GstBuffer * buffer = NULL;
    GstMapInfo map;

    // check callback
    if (!thiz || !thiz->f_app_sink_callback) {
        gst_sample_unref(p_sample);
        return GST_FLOW_OK;
    }

    buffer = gst_sample_get_buffer(p_sample);
    if (!buffer) {
        gst_sample_unref(p_sample);
        return GST_FLOW_ERROR;
    }

    // map buffer
    if (!gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        gst_sample_unref(p_sample);
        return GST_FLOW_ERROR;
    }

    // check data size and validity
    if (map.data && map.size >= sizeof(nn_result_t)) {
        nn_result_t *result = (nn_result_t *)map.data;
        // invoke app callback here
        thiz->f_app_sink_callback(thiz->p_app_sink_callback_ctx,
            result->detections, result->valid_det_count,
            NULL, 0, 0);
    } else {
        // data size mismatch, call with empty result
        thiz->f_app_sink_callback(thiz->p_app_sink_callback_ctx,
            NULL, 0, NULL, 0, 0);
    }

    // unmap and cleanup
    gst_buffer_unmap(buffer, &map);
    gst_sample_unref(p_sample);

    return GST_FLOW_OK;
}

// error callback
static void error_callback(GstBus * bus, GstMessage * msg,
    pipeline_uri_dec_inference_ctx_t * thiz)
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

// eos callback
static void eos_callback(GstBus * bus, GstMessage * msg,
    pipeline_uri_dec_inference_ctx_t * thiz)
{
    (void)bus;
    (void)msg;

    printf("End of stream reached\n");

    // exit loop
    if (thiz->main_loop) {
        g_main_loop_quit(thiz->main_loop);
    }
}

// apply settings string to element (gst-launch style: "key1=value1 key2=value2")
static void apply_settings_string(GstElement *element, const char *settings)
{
    if (!settings || !element) return;

    gchar **pairs = g_strsplit(settings, " ", -1);
    for (int i = 0; pairs[i]; i++) {
        // skip empty strings
        if (strlen(pairs[i]) == 0) continue;

        gchar **kv = g_strsplit(pairs[i], "=", 2);
        if (kv[0] && kv[1]) {
            // find property and set
            GParamSpec *pspec = g_object_class_find_property(
                G_OBJECT_GET_CLASS(element), kv[0]);
            if (pspec) {
                // use gst_util_set_object_arg to handle type conversion
                gst_util_set_object_arg(G_OBJECT(element), kv[0], kv[1]);
                GST_DEBUG("Set property %s=%s on element %s",
                    kv[0], kv[1], GST_ELEMENT_NAME(element));
            } else {
                GST_WARNING("Property %s not found on element %s",
                    kv[0], GST_ELEMENT_NAME(element));
            }
        }
        g_strfreev(kv);
    }
    g_strfreev(pairs);
}

// source-setup callback for configuring internal source element (rtspsrc, etc.)
static void on_source_setup(GstElement *uridecodebin,
                            GstElement *source,
                            gpointer data)
{
    (void)uridecodebin;
    pipeline_uri_dec_inference_ctx_t *thiz = (pipeline_uri_dec_inference_ctx_t *)data;

    GST_INFO("source-setup: source element type is %s",
        G_OBJECT_TYPE_NAME(source));

    // apply source settings if provided
    if (thiz->source_settings) {
        apply_settings_string(source, thiz->source_settings);
    }
}

// mlinference mode - not implemented yet, reserved for future
static int __create_gst_pipeline_uri_dec_inference_ambagst(
    pipeline_uri_dec_inference_params_t * p_param,
    pipeline_uri_dec_inference_ctx_t * thiz)
{
    (void)p_param;
    (void)thiz;

    printf("error: mlinference mode is not supported yet for uri_dec_inference\n");
    printf("please use nnstreamer mode (use_nnstreamer=1)\n");

    return -1;
}

// nnstreamer mode using gst_parse_launch for reliable dynamic pad handling
static int __create_gst_pipeline_uri_dec_inference_nnstreamer(
    pipeline_uri_dec_inference_params_t * p_param,
    pipeline_uri_dec_inference_ctx_t * thiz)
{
    GError *error = NULL;
    GString *pipeline_str = g_string_new(NULL);

    // build pipeline string like gst-launch
    // uridecodebin with name for later retrieval
    g_string_append_printf(pipeline_str, "uridecodebin name=uridec uri=\"%s\" ", p_param->uri);

    // add uridecodebin settings if provided
    if (p_param->uridecodebin_settings) {
        g_string_append_printf(pipeline_str, "%s ", p_param->uridecodebin_settings);
    }

    g_string_append(pipeline_str, "! ");

    // video convert (optional but recommended)
    if (p_param->video_convert_element_name && strlen(p_param->video_convert_element_name) > 0) {
        g_string_append_printf(pipeline_str, "%s ! video/x-raw,format=NV12 ! ",
            p_param->video_convert_element_name);
    }

    // video scale (optional)
    if (p_param->scaled_width > 0 && p_param->scaled_height > 0) {
        g_string_append_printf(pipeline_str,
            "videoscale ! video/x-raw,width=%d,height=%d ! ",
            p_param->scaled_width, p_param->scaled_height);
    }

    // tensor_converter
    g_string_append(pipeline_str, "tensor_converter ! ");

    // tensor_filter
    g_string_append(pipeline_str, "tensor_filter framework=amba_cvflow ");
    if (p_param->nn_model_path) {
        g_string_append_printf(pipeline_str, "model=\"%s\" ", p_param->nn_model_path);
    }
    if (p_param->tensor_filter_custom_value) {
        g_string_append_printf(pipeline_str, "custom=\"%s\" ", p_param->tensor_filter_custom_value);
    }
    g_string_append(pipeline_str, "! ");

    // tensor_decoder
    g_string_append(pipeline_str, "tensor_decoder ");
    if (p_param->tensor_decoder_mode_value) {
        g_string_append_printf(pipeline_str, "mode=%s ", p_param->tensor_decoder_mode_value);
    } else {
        g_string_append(pipeline_str, "mode=bounding_boxes_ori ");
    }
    if (p_param->tensor_decoder_option1_value) {
        g_string_append_printf(pipeline_str, "option1=%s ", p_param->tensor_decoder_option1_value);
    }
    if (p_param->nn_model_label_path) {
        g_string_append_printf(pipeline_str, "option2=\"%s\" ", p_param->nn_model_label_path);
    }
    if (p_param->tensor_decoder_option4_value) {
        g_string_append_printf(pipeline_str, "option4=%s ", p_param->tensor_decoder_option4_value);
    }
    if (p_param->tensor_decoder_option5_value) {
        g_string_append_printf(pipeline_str, "option5=%s ", p_param->tensor_decoder_option5_value);
    }
    g_string_append(pipeline_str, "! ");

    // queue before appsink to decouple threads and reduce race conditions
    g_string_append(pipeline_str, "queue max-size-buffers=2 leaky=downstream ! ");

    // appsink with buffer limiting to prevent memory buildup
    g_string_append(pipeline_str, "appsink name=appsink emit-signals=true sync=false max-buffers=1 drop=true");

    printf("Pipeline: %s\n", pipeline_str->str);

    // create pipeline using gst_parse_launch
    thiz->pipeline = gst_parse_launch(pipeline_str->str, &error);
    g_string_free(pipeline_str, TRUE);

    if (error) {
        printf("Failed to create pipeline: %s\n", error->message);
        g_error_free(error);
        return -1;
    }

    if (!thiz->pipeline) {
        printf("Pipeline is NULL\n");
        return -1;
    }

    // get appsink element and connect callback
    thiz->app_sink = gst_bin_get_by_name(GST_BIN(thiz->pipeline), "appsink");
    if (!thiz->app_sink) {
        printf("Failed to get appsink from pipeline\n");
        gst_object_unref(thiz->pipeline);
        thiz->pipeline = NULL;
        return -1;
    }

    g_signal_connect(thiz->app_sink, "new-sample",
        G_CALLBACK(output_sample_callback), thiz);

    // get uridecodebin and connect source-setup signal if source_settings provided
    if (p_param->source_settings && strlen(p_param->source_settings) > 0) {
        GstElement *uridec = gst_bin_get_by_name(GST_BIN(thiz->pipeline), "uridec");
        if (uridec) {
            thiz->source_settings = p_param->source_settings;
            g_signal_connect(uridec, "source-setup",
                G_CALLBACK(on_source_setup), thiz);
            gst_object_unref(uridec);
        } else {
            GST_WARNING("Failed to get uridecodebin from pipeline");
        }
    }

    // message bus
    thiz->bus = gst_element_get_bus(thiz->pipeline);
    gst_bus_add_signal_watch(thiz->bus);
    g_signal_connect(G_OBJECT(thiz->bus), "message::error",
        (GCallback) error_callback, thiz);
    g_signal_connect(G_OBJECT(thiz->bus), "message::eos",
        (GCallback) eos_callback, thiz);

    // output status information and property notifications
    if (verbose) {
        thiz->deep_notify_id =
            gst_element_add_property_deep_notify_watch(thiz->pipeline, NULL, TRUE);
    }

    return 0;
}


void * create_gst_pipeline_uri_dec_inference(
    pipeline_uri_dec_inference_params_t * p_param)
{
    pipeline_uri_dec_inference_ctx_t * thiz = NULL;
    int ret = 0;

    // basic parameters check
    if (!p_param) {
        printf("error: null p_param\n");
        return NULL;
    }

    if (!p_param->uri) {
        printf("error: null uri\n");
        return NULL;
    }

    if (!p_param->nn_model_path) {
        printf("warning: null nn model path\n");
    }

    if (!p_param->nn_model_label_path) {
        printf("warning: null nn model label path\n");
    }

    // print configuration info
    if (p_param->video_convert_element_name && strlen(p_param->video_convert_element_name) > 0) {
        printf("info: using video convert element: %s (output format: NV12)\n",
            p_param->video_convert_element_name);
    }

    if (p_param->scaled_width > 0 && p_param->scaled_height > 0) {
        printf("info: using video scale: %dx%d\n",
            p_param->scaled_width, p_param->scaled_height);
    }

    // allocate thiz
    thiz = (pipeline_uri_dec_inference_ctx_t *)
        malloc(sizeof(pipeline_uri_dec_inference_ctx_t));
    if (!thiz) {
        printf("create context failed\n");
        return NULL;
    }
    memset(thiz, 0x0, sizeof(*thiz));

    // save callback context
    thiz->f_app_sink_callback = p_param->f_app_sink_callback;
    thiz->p_app_sink_callback_ctx = p_param->p_app_sink_callback_ctx;

    // initialize gstreamer if not already initialized
    if (!gst_is_initialized()) {
        gst_init(&p_param->param_argc, &p_param->param_argv);
    }

    // set loglevel
    if (!gst_debug_is_active()) {
        gst_debug_set_active(TRUE);
        gst_debug_set_default_threshold(GST_LEVEL_ERROR);
    }

    if (!p_param->use_nnstreamer) {
        ret = __create_gst_pipeline_uri_dec_inference_ambagst(p_param, thiz);
    } else {
        ret = __create_gst_pipeline_uri_dec_inference_nnstreamer(p_param, thiz);
    }

    if (ret) {
        printf("__create_gst_pipeline_uri_dec_inference_xxx failed\n");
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

int run_gst_pipeline_uri_dec_inference(
    void * p_ctx)
{
    pipeline_uri_dec_inference_ctx_t * thiz =
        (pipeline_uri_dec_inference_ctx_t *) p_ctx;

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

int quit_gst_pipeline_uri_dec_inference(
    void * p_ctx)
{
    pipeline_uri_dec_inference_ctx_t * thiz = (pipeline_uri_dec_inference_ctx_t *) p_ctx;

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


void destroy_gst_pipeline_uri_dec_inference(
    void * p_ctx)
{
    pipeline_uri_dec_inference_ctx_t * thiz =
        (pipeline_uri_dec_inference_ctx_t *) p_ctx;

    if (!thiz) {
        printf("error: null params\n");
        return;
    }

    if (thiz->pipeline) {
        if (thiz->deep_notify_id != 0) {
            g_signal_handler_disconnect(thiz->pipeline, thiz->deep_notify_id);
        }
        gst_object_unref(thiz->bus);

        gst_element_set_state(thiz->pipeline, GST_STATE_NULL);
        gst_object_unref(thiz->pipeline);
        thiz->pipeline = NULL;
    }

    free(thiz);
    thiz = NULL;
}

