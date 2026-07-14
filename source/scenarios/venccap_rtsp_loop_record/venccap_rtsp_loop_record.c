/*
 * venccap_rtsp_loop_record.c
 *
 * History:
 *    2025/11/26 [Yang Yu] - created file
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
#include <gst/rtsp-server/rtsp-server.h>

#include "amba_gst_helper_if.h"

#define DEFAULT_INTERPIPE_VIDEO_NAME "video_pipe"
#define DEFAULT_INTERPIPE_AUDIO_NAME "audio_pipe"

// helper function to get video parser based on format
static const char * get_video_parser(const char * format)
{
    if (!format || strcmp(format, "h264") == 0) {
        return "h264parse";
    }
    if (strcmp(format, "h265") == 0 || strcmp(format, "hevc") == 0) {
        return "h265parse";
    }
    if (strcmp(format, "mjpeg") == 0 || strcmp(format, "jpeg") == 0) {
        return "identity";  // MJPEG doesn't need parsing
    }
    return "h264parse";  // default
}

// helper function to get video RTSP payloader based on format
static const char * get_video_payloader(const char * format)
{
    if (!format || strcmp(format, "h264") == 0) {
        return "rtph264pay";
    }
    if (strcmp(format, "h265") == 0 || strcmp(format, "hevc") == 0) {
        return "rtph265pay";
    }
    if (strcmp(format, "mjpeg") == 0 || strcmp(format, "jpeg") == 0) {
        return "rtpjpegpay";
    }
    return "rtph264pay";  // default
}

// helper function to get audio parser based on format
static const char * get_audio_parser(const char * format, const char * encoder)
{
    if (format) {
        if (strcmp(format, "opus") == 0) return "opusparse";
        if (strcmp(format, "aac") == 0) return "aacparse";
    }
    if (encoder) {
        if (strstr(encoder, "opus")) return "opusparse";
        if (strstr(encoder, "aac")) return "aacparse";
    }
    return "opusparse";  // default
}

// helper function to get audio RTSP payloader based on format
static const char * get_audio_payloader(const char * format, const char * encoder)
{
    if (format) {
        if (strcmp(format, "opus") == 0) return "rtpopuspay";
        if (strcmp(format, "aac") == 0) return "rtpmp4apay";
    }
    if (encoder) {
        if (strstr(encoder, "opus")) return "rtpopuspay";
        if (strstr(encoder, "aac")) return "rtpmp4apay";
    }
    return "rtpopuspay";  // default
}

typedef struct {
    // pipelines
    GstElement * video_source_pipeline;
    GstElement * audio_source_pipeline;
    GstElement * record_pipeline;

    // RTSP server
    GstRTSPServer * rtsp_server;
    GstRTSPMountPoints * rtsp_mounts;
    GstRTSPMediaFactory * rtsp_factory;

    // main loop
    GMainLoop * main_loop;

    // cleanup flag
    gboolean cleanup_done;

    // audio enabled flag (FALSE if audio_source_element is NULL)
    gboolean audio_enabled;
} pipeline_venccap_rtsp_loop_record_ctx_t;

// bus message callback
static void on_bus_message(GstBus * bus, GstMessage * message, gpointer user_data)
{
    (void)bus;  // unused parameter
    GstElement *pipeline = GST_ELEMENT (user_data);
    const gchar *pipeline_name = GST_OBJECT_NAME (pipeline);

    switch (GST_MESSAGE_TYPE (message)) {
      case GST_MESSAGE_ERROR:{
        GError *err;
        gchar *debug;

        gst_message_parse_error (message, &err, &debug);
        g_printerr ("%s: Error: %s\n", pipeline_name, err->message);
        g_printerr ("Debug info: %s\n", debug ? debug : "none");
        g_error_free (err);
        g_free (debug);
        break;
      }
      case GST_MESSAGE_WARNING:{
        GError *err;
        gchar *debug;

        gst_message_parse_warning (message, &err, &debug);
        g_printerr ("%s: Warning: %s\n", pipeline_name, err->message);
        g_printerr ("Debug info: %s\n", debug ? debug : "none");
        g_error_free (err);
        g_free (debug);
        break;
      }
      case GST_MESSAGE_EOS:
        g_print ("%s: End of stream\n", pipeline_name);
        break;
      case GST_MESSAGE_STATE_CHANGED:{
        GstState old_state, new_state, pending_state;
        gst_message_parse_state_changed (message, &old_state, &new_state,
            &pending_state);
        if (GST_OBJECT (message->src) == GST_OBJECT (pipeline)) {
          g_print ("%s: State changed from %s to %s\n", pipeline_name,
              gst_element_state_get_name (old_state),
              gst_element_state_get_name (new_state));
        }
        break;
      }
      default:
        break;
    }
}

// create video source pipeline
static int __create_video_source_pipeline(
    pipeline_venccap_rtsp_loop_record_params_t * p_param,
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz)
{
    GstBus *bus;
    gchar *launch_line;
    const char * interpipe_video_name = p_param->interpipe_video_name;
    const char * video_enc_settings = p_param->video_enc_settings;

    if (!interpipe_video_name) {
        interpipe_video_name = DEFAULT_INTERPIPE_VIDEO_NAME;
    }

    // build launch line: amba_venccap2 stream-id={id} [enc_settings] ! queue ! interpipesink
    if (video_enc_settings && strlen(video_enc_settings) > 0) {
        launch_line = g_strdup_printf (
            "amba_venccap2 stream-id=%d enc=%s ! queue ! "
            "interpipesink name=%s max-buffers=0",
            p_param->video_stream_id, video_enc_settings, interpipe_video_name);
    } else {
        launch_line = g_strdup_printf (
            "amba_venccap2 stream-id=%d ! queue ! "
            "interpipesink name=%s max-buffers=0",
            p_param->video_stream_id, interpipe_video_name);
    }

    thiz->video_source_pipeline = gst_parse_launch (launch_line, NULL);
    g_free (launch_line);

    if (!thiz->video_source_pipeline) {
        GST_ERROR("Failed to create video source pipeline\n");
        return -1;
    }

    bus = gst_pipeline_get_bus (GST_PIPELINE (thiz->video_source_pipeline));
    gst_bus_add_signal_watch (bus);
    g_signal_connect (bus, "message", G_CALLBACK (on_bus_message),
        thiz->video_source_pipeline);
    g_object_unref (bus);

    GST_INFO("Video source pipeline created\n");

    return 0;
}

// create audio source pipeline
static int __create_audio_source_pipeline(
    pipeline_venccap_rtsp_loop_record_params_t * p_param,
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz)
{
    GstBus *bus;
    gchar *launch_line;
    const char * interpipe_audio_name = p_param->interpipe_audio_name;
    const char * audio_source_element = p_param->audio_source_element;
    const char * audio_source_settings = p_param->audio_source_settings;
    const char * audio_encoder = p_param->audio_encoder;
    const char * audio_encoder_settings = p_param->audio_encoder_settings;

    if (!interpipe_audio_name) {
        interpipe_audio_name = DEFAULT_INTERPIPE_AUDIO_NAME;
    }

    if (!audio_source_element) {
        audio_source_element = "alsasrc";
    }

    if (!audio_encoder) {
        audio_encoder = "opusenc";
    }

    // build launch line: {audio_source} [source_settings] ! queue ! {encoder} [encoder_settings] ! interpipesink
    if (audio_source_settings && strlen(audio_source_settings) > 0) {
        if (audio_encoder_settings && strlen(audio_encoder_settings) > 0) {
            launch_line = g_strdup_printf (
                "%s %s ! queue ! "
                "%s %s ! "
                "interpipesink name=%s max-buffers=0",
                audio_source_element, audio_source_settings,
                audio_encoder, audio_encoder_settings, interpipe_audio_name);
        } else {
            launch_line = g_strdup_printf (
                "%s %s ! queue ! "
                "%s ! "
                "interpipesink name=%s max-buffers=0",
                audio_source_element, audio_source_settings,
                audio_encoder, interpipe_audio_name);
        }
    } else {
        if (audio_encoder_settings && strlen(audio_encoder_settings) > 0) {
            launch_line = g_strdup_printf (
                "%s ! queue ! "
                "%s %s ! "
                "interpipesink name=%s max-buffers=0",
                audio_source_element,
                audio_encoder, audio_encoder_settings, interpipe_audio_name);
        } else {
            launch_line = g_strdup_printf (
                "%s ! queue ! "
                "%s ! "
                "interpipesink name=%s max-buffers=0",
                audio_source_element,
                audio_encoder, interpipe_audio_name);
        }
    }

    thiz->audio_source_pipeline = gst_parse_launch (launch_line, NULL);
    g_free (launch_line);

    if (!thiz->audio_source_pipeline) {
        GST_ERROR("Failed to create audio source pipeline\n");
        return -1;
    }

    bus = gst_pipeline_get_bus (GST_PIPELINE (thiz->audio_source_pipeline));
    gst_bus_add_signal_watch (bus);
    g_signal_connect (bus, "message", G_CALLBACK (on_bus_message),
        thiz->audio_source_pipeline);
    g_object_unref (bus);

    GST_INFO("Audio source pipeline created\n");

    return 0;
}

// create record pipeline
static int __create_record_pipeline(
    pipeline_venccap_rtsp_loop_record_params_t * p_param,
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz)
{
    GstBus *bus;
    gchar *launch_line;
    const char * interpipe_video_name = p_param->interpipe_video_name;
    const char * interpipe_audio_name = p_param->interpipe_audio_name;
    const char * video_parser;
    const char * audio_parser;

    if (!interpipe_video_name) {
        interpipe_video_name = DEFAULT_INTERPIPE_VIDEO_NAME;
    }
    if (!interpipe_audio_name) {
        interpipe_audio_name = DEFAULT_INTERPIPE_AUDIO_NAME;
    }

    // get parsers based on format
    video_parser = get_video_parser(p_param->video_format);
    audio_parser = get_audio_parser(p_param->audio_format, p_param->audio_encoder);

    // build launch line for record pipeline
    if (thiz->audio_enabled) {
        // Video + Audio record pipeline
        // For MJPEG, identity element can be skipped, but we keep it for consistency
        if (strcmp(video_parser, "identity") == 0) {
            launch_line = g_strdup_printf (
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! "
                "mux.video "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "mux.audio_0 "
                "msplitmuxsink name=mux muxer=qtmux max-files=%d max-size-time=%llu location=%s_%%08d.mp4",
                interpipe_video_name,
                interpipe_audio_name, audio_parser,
                p_param->max_files, p_param->max_size_time, p_param->output_file_path);
        } else {
            launch_line = g_strdup_printf (
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "mux.video "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "mux.audio_0 "
                "msplitmuxsink name=mux muxer=qtmux max-files=%d max-size-time=%llu location=%s_%%08d.mp4",
                interpipe_video_name, video_parser,
                interpipe_audio_name, audio_parser,
                p_param->max_files, p_param->max_size_time, p_param->output_file_path);
        }
    } else {
        // Video only record pipeline (audio disabled)
        if (strcmp(video_parser, "identity") == 0) {
            launch_line = g_strdup_printf (
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! "
                "msplitmuxsink name=mux muxer=qtmux max-files=%d max-size-time=%llu location=%s_%%08d.mp4",
                interpipe_video_name,
                p_param->max_files, p_param->max_size_time, p_param->output_file_path);
        } else {
            launch_line = g_strdup_printf (
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "msplitmuxsink name=mux muxer=qtmux max-files=%d max-size-time=%llu location=%s_%%08d.mp4",
                interpipe_video_name, video_parser,
                p_param->max_files, p_param->max_size_time, p_param->output_file_path);
        }
    }

    thiz->record_pipeline = gst_parse_launch (launch_line, NULL);
    g_free (launch_line);

    if (!thiz->record_pipeline) {
        GST_ERROR("Failed to create record pipeline\n");
        return -1;
    }

    bus = gst_pipeline_get_bus (GST_PIPELINE (thiz->record_pipeline));
    gst_bus_add_signal_watch (bus);
    g_signal_connect (bus, "message", G_CALLBACK (on_bus_message),
        thiz->record_pipeline);
    g_object_unref (bus);

    GST_INFO("Record pipeline created, will record to: %s\n", p_param->output_file_path);

    return 0;
}

// create RTSP server
static int __create_rtsp_server(
    pipeline_venccap_rtsp_loop_record_params_t * p_param,
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz)
{
    gchar *rtsp_launch_line;
    const char * interpipe_video_name = p_param->interpipe_video_name;
    const char * interpipe_audio_name = p_param->interpipe_audio_name;
    const char * video_parser;
    const char * video_payloader;
    const char * audio_parser;
    const char * audio_payloader;

    if (!interpipe_video_name) {
        interpipe_video_name = DEFAULT_INTERPIPE_VIDEO_NAME;
    }
    if (!interpipe_audio_name) {
        interpipe_audio_name = DEFAULT_INTERPIPE_AUDIO_NAME;
    }

    // get parsers and payloaders based on format
    video_parser = get_video_parser(p_param->video_format);
    video_payloader = get_video_payloader(p_param->video_format);
    audio_parser = get_audio_parser(p_param->audio_format, p_param->audio_encoder);
    audio_payloader = get_audio_payloader(p_param->audio_format, p_param->audio_encoder);

    // create server instance
    thiz->rtsp_server = gst_rtsp_server_new ();
    if (!thiz->rtsp_server) {
        GST_ERROR("Failed to create RTSP server\n");
        return -1;
    }

    g_object_set (thiz->rtsp_server, "service", p_param->rtsp_port, NULL);

    // get mount points
    thiz->rtsp_mounts = gst_rtsp_server_get_mount_points (thiz->rtsp_server);
    if (!thiz->rtsp_mounts) {
        GST_ERROR("Failed to get RTSP mount points\n");
        g_object_unref (thiz->rtsp_server);
        thiz->rtsp_server = NULL;
        return -1;
    }

    // create factory
    thiz->rtsp_factory = gst_rtsp_media_factory_new ();
    if (!thiz->rtsp_factory) {
        GST_ERROR("Failed to create RTSP media factory\n");
        g_object_unref (thiz->rtsp_mounts);
        g_object_unref (thiz->rtsp_server);
        thiz->rtsp_mounts = NULL;
        thiz->rtsp_server = NULL;
        return -1;
    }

    // build RTSP launch line
    if (thiz->audio_enabled) {
        // Video + Audio RTSP stream
        // For MJPEG, skip parser (identity element)
        if (strcmp(video_parser, "identity") == 0) {
            rtsp_launch_line = g_strdup_printf (
                "( "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! "
                "%s name=pay0 pt=96 "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "%s name=pay1 pt=97 "
                ")", interpipe_video_name, video_payloader,
                interpipe_audio_name, audio_parser, audio_payloader);
        } else {
            rtsp_launch_line = g_strdup_printf (
                "( "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "%s name=pay0 pt=96 "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "%s name=pay1 pt=97 "
                ")", interpipe_video_name, video_parser, video_payloader,
                interpipe_audio_name, audio_parser, audio_payloader);
        }
    } else {
        // Video only RTSP stream (audio disabled)
        if (strcmp(video_parser, "identity") == 0) {
            rtsp_launch_line = g_strdup_printf (
                "( "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! "
                "%s name=pay0 pt=96 "
                ")", interpipe_video_name, video_payloader);
        } else {
            rtsp_launch_line = g_strdup_printf (
                "( "
                "interpipesrc listen-to=%s is-live=true do-timestamp=true stream-sync=0 ! "
                "queue ! %s ! "
                "%s name=pay0 pt=96 "
                ")", interpipe_video_name, video_parser, video_payloader);
        }
    }

    gst_rtsp_media_factory_set_launch (thiz->rtsp_factory, rtsp_launch_line);
    g_free (rtsp_launch_line);
    gst_rtsp_media_factory_set_shared (thiz->rtsp_factory, TRUE);

    // attach factory to mount point
    gst_rtsp_mount_points_add_factory (thiz->rtsp_mounts, p_param->rtsp_mount_point, thiz->rtsp_factory);

    // don't need the ref to mounts anymore
    g_object_unref (thiz->rtsp_mounts);
    thiz->rtsp_mounts = NULL;

    // attach server to default maincontext
    if (gst_rtsp_server_attach (thiz->rtsp_server, NULL) == 0) {
        GST_ERROR("Failed to attach RTSP server\n");
        g_object_unref (thiz->rtsp_factory);
        g_object_unref (thiz->rtsp_server);
        thiz->rtsp_factory = NULL;
        thiz->rtsp_server = NULL;
        return -1;
    }

    g_print("RTSP server started at rtsp://127.0.0.1:%s%s\n", p_param->rtsp_port, p_param->rtsp_mount_point);

    return 0;
}

// cleanup pipelines
static void __cleanup_pipelines(pipeline_venccap_rtsp_loop_record_ctx_t * thiz)
{
    GstBus *bus;
    GstMessage *msg;
    GstStateChangeReturn ret;

    // Prevent multiple calls to cleanup
    if (thiz->cleanup_done) {
        return;
    }
    thiz->cleanup_done = TRUE;

    // cleanup record pipeline (send EOS first)
    if (thiz->record_pipeline) {
        GST_INFO("Stopping record pipeline\n");

        // Send EOS event to ensure MP4 file is properly finalized
        GST_INFO("Sending EOS to record pipeline...\n");
        if (gst_element_send_event (thiz->record_pipeline, gst_event_new_eos ())) {
            // Wait for EOS message on the bus with a timeout (3 seconds)
            bus = gst_pipeline_get_bus (GST_PIPELINE (thiz->record_pipeline));
            msg = gst_bus_timed_pop_filtered (bus, 3 * GST_SECOND,
                GST_MESSAGE_EOS | GST_MESSAGE_ERROR);

            if (msg) {
                if (GST_MESSAGE_TYPE (msg) == GST_MESSAGE_EOS) {
                    GST_INFO("Record pipeline received EOS, MP4 file should be complete\n");
                } else if (GST_MESSAGE_TYPE (msg) == GST_MESSAGE_ERROR) {
                    GError *err;
                    gchar *debug;
                    gst_message_parse_error (msg, &err, &debug);
                    g_printerr ("Record pipeline error while waiting for EOS: %s\n",
                        err->message);
                    g_error_free (err);
                    g_free (debug);
                }
                gst_message_unref (msg);
            } else {
                g_printerr ("Timeout waiting for EOS from record pipeline\n");
            }
            gst_object_unref (bus);
        } else {
            g_printerr ("Failed to send EOS to record pipeline\n");
        }

        // Now safely stop the pipeline
        ret = gst_element_set_state (thiz->record_pipeline, GST_STATE_NULL);
        if (ret == GST_STATE_CHANGE_ASYNC) {
            // Wait for the state change to complete
            ret = gst_element_get_state (thiz->record_pipeline, NULL, NULL,
                GST_CLOCK_TIME_NONE);
        }

        gst_object_unref (thiz->record_pipeline);
        thiz->record_pipeline = NULL;
    }

    // cleanup audio source pipeline
    if (thiz->audio_source_pipeline) {
        GST_INFO("Stopping audio source pipeline\n");
        gst_element_set_state (thiz->audio_source_pipeline, GST_STATE_NULL);
        gst_object_unref (thiz->audio_source_pipeline);
        thiz->audio_source_pipeline = NULL;
    }

    // cleanup video source pipeline
    if (thiz->video_source_pipeline) {
        GST_INFO("Stopping video source pipeline\n");
        gst_element_set_state (thiz->video_source_pipeline, GST_STATE_NULL);
        gst_object_unref (thiz->video_source_pipeline);
        thiz->video_source_pipeline = NULL;
    }

    // cleanup RTSP server
    if (thiz->rtsp_factory) {
        g_object_unref (thiz->rtsp_factory);
        thiz->rtsp_factory = NULL;
    }

    if (thiz->rtsp_server) {
        g_object_unref (thiz->rtsp_server);
        thiz->rtsp_server = NULL;
    }
}

void * create_gst_pipeline_venccap_rtsp_loop_record(
    pipeline_venccap_rtsp_loop_record_params_t * p_param)
{
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz = NULL;
    int ret = 0;

    // basic parameters check
    if (!p_param) {
        g_printerr("error: null p_param\n");
        return NULL;
    }

    if (!p_param->rtsp_port) {
        g_printerr("error: null rtsp_port\n");
        return NULL;
    }

    if (!p_param->rtsp_mount_point) {
        g_printerr("error: null rtsp_mount_point\n");
        return NULL;
    }

    if (!p_param->output_file_path) {
        g_printerr("error: null output_file_path\n");
        return NULL;
    }

    // allocate context
    thiz = (pipeline_venccap_rtsp_loop_record_ctx_t *)
        malloc(sizeof(pipeline_venccap_rtsp_loop_record_ctx_t));
    if (!thiz) {
        GST_ERROR("create context failed\n");
        return NULL;
    }
    memset(thiz, 0x0, sizeof(*thiz));

    // determine if audio is enabled based on audio_source_element
    // audio is disabled when audio_source_element is NULL
    thiz->audio_enabled = (p_param->audio_source_element != NULL) ? TRUE : FALSE;

    if (thiz->audio_enabled) {
        if (!p_param->audio_encoder) {
            GST_WARNING("warning: null audio_encoder, using default opusenc\n");
        }
    } else {
        g_print("Audio disabled (audio_source_element is NULL)\n");
    }

    //set loglevel
    if (!gst_debug_is_active()) {
        gst_debug_set_active(TRUE);
        gst_debug_set_default_threshold(GST_LEVEL_ERROR);
    }

    // initialize gstreamer
    gst_init(&p_param->param_argc, &p_param->param_argv);

    // create video source pipeline
    ret = __create_video_source_pipeline(p_param, thiz);
    if (ret) {
        g_printerr("__create_video_source_pipeline failed\n");
        free(thiz);
        return NULL;
    }

    // create audio source pipeline (only if audio is enabled)
    if (thiz->audio_enabled) {
        ret = __create_audio_source_pipeline(p_param, thiz);
        if (ret) {
            g_printerr("__create_audio_source_pipeline failed\n");
            __cleanup_pipelines(thiz);
            free(thiz);
            return NULL;
        }
    }

    // create record pipeline
    ret = __create_record_pipeline(p_param, thiz);
    if (ret) {
        g_printerr("__create_record_pipeline failed\n");
        __cleanup_pipelines(thiz);
        free(thiz);
        return NULL;
    }

    // create RTSP server
    ret = __create_rtsp_server(p_param, thiz);
    if (ret) {
        g_printerr("__create_rtsp_server failed\n");
        __cleanup_pipelines(thiz);
        free(thiz);
        return NULL;
    }

    return thiz;
}

int run_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx)
{
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz =
        (pipeline_venccap_rtsp_loop_record_ctx_t *) p_ctx;
    GstStateChangeReturn ret;

    if (!thiz) {
        g_printerr("error: null params\n");
        return (-1);
    }

    // start record pipeline
    ret = gst_element_set_state (thiz->record_pipeline, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        g_printerr("Failed to start record pipeline\n");
        return -1;
    }
    g_print("Record pipeline started\n");

    // start video source pipeline
    ret = gst_element_set_state (thiz->video_source_pipeline, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        g_printerr("Failed to start video source pipeline\n");
        return -1;
    }
    g_print("Video source pipeline started\n");

    // start audio source pipeline (only if audio is enabled)
    if (thiz->audio_enabled && thiz->audio_source_pipeline) {
        ret = gst_element_set_state (thiz->audio_source_pipeline, GST_STATE_PLAYING);
        if (ret == GST_STATE_CHANGE_FAILURE) {
            g_printerr("Failed to start audio source pipeline\n");
            return -1;
        }
        g_print("Audio source pipeline started\n");
    }

    // create and run main loop
    thiz->main_loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(thiz->main_loop);

    return 0;
}

int quit_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx)
{
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz =
        (pipeline_venccap_rtsp_loop_record_ctx_t *) p_ctx;

    if (!thiz) {
        g_printerr("error: null params\n");
        return (-1);
    }

    // cleanup pipelines first (send EOS and wait for completion)
    // This ensures recording files are properly finalized before exiting
    __cleanup_pipelines(thiz);

    // trigger exit
    if (thiz->main_loop) {
        g_main_loop_quit(thiz->main_loop);
        thiz->main_loop = NULL;
    }

    return 0;
}

void destroy_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx)
{
    pipeline_venccap_rtsp_loop_record_ctx_t * thiz =
        (pipeline_venccap_rtsp_loop_record_ctx_t *) p_ctx;

    if (!thiz) {
        g_printerr("error: null params\n");
        return;
    }

    // cleanup pipelines if not already done (safety check in case destroy is called without quit)
    __cleanup_pipelines(thiz);

    // cleanup main loop
    if (thiz->main_loop) {
        g_main_loop_unref(thiz->main_loop);
        thiz->main_loop = NULL;
    }

    free(thiz);
    thiz = NULL;
}

