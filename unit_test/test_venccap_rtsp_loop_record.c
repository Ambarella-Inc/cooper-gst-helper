/*
 * test_venccap_rtsp_loop_record.c
 *
 * History:
 *    2025/11/26 [Yang Yu] - Created file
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

#include <signal.h>
#include <stdlib.h>
#include <stdio.h>

#include <gst/gst.h>
#include <glib.h>

#include "amba_gst_helper_if.h"

#define DEFAULT_RTSP_PORT "8554"
#define DEFAULT_MOUNT "/test"
#define DEFAULT_OUTPUT_FILE "/tmp/output"
#define DEFAULT_MAX_FILES 5
#define DEFAULT_MAX_SIZE_TIME 5ULL  // 5 seconds
#define DEFAULT_VIDEO_STREAM_ID 0
#define DEFAULT_VIDEO_FORMAT "h264"
#define DEFAULT_AUDIO_FORMAT "opus"

static char *port = (char *) DEFAULT_RTSP_PORT;
static char *mount = (char *) DEFAULT_MOUNT;
static char *output_file = (char *) DEFAULT_OUTPUT_FILE;
static int max_files = DEFAULT_MAX_FILES;
static unsigned long long max_size_time = DEFAULT_MAX_SIZE_TIME;
static int video_stream_id = DEFAULT_VIDEO_STREAM_ID;
static char *video_format = (char *) DEFAULT_VIDEO_FORMAT;
static char *audio_format = (char *) DEFAULT_AUDIO_FORMAT;
static gboolean no_audio = FALSE;

static void *pipeline_ctx = NULL;

static GOptionEntry entries[] = {
    {"port", 'p', 0, G_OPTION_ARG_STRING, &port,
        "Port to listen on (default: " DEFAULT_RTSP_PORT ")", "PORT"},
    {"mount", 'm', 0, G_OPTION_ARG_STRING, &mount,
        "Mountpoint (default: " DEFAULT_MOUNT ")", "MOUNT"},
    {"output", 'o', 0, G_OPTION_ARG_STRING, &output_file,
        "Output file for recording (default: " DEFAULT_OUTPUT_FILE ")", "FILE"},
    {"max-files", 'n', 0, G_OPTION_ARG_INT, &max_files,
        "Maximum number of files limit (default: 5)", "NUM"},
    {"max-size-time", 't', 0, G_OPTION_ARG_INT64, &max_size_time,
        "Maximum duration limit in seconds (default: 5)", "TIME"},
    {"video-stream-id", 's', 0, G_OPTION_ARG_INT, &video_stream_id,
        "Video stream ID (default: 0)", "ID"},
    {"video-format", 'v', 0, G_OPTION_ARG_STRING, &video_format,
        "Video format: h264, h265, mjpeg (default: " DEFAULT_VIDEO_FORMAT ")", "FORMAT"},
    {"audio-format", 'a', 0, G_OPTION_ARG_STRING, &audio_format,
        "Audio format: opus, aac (default: " DEFAULT_AUDIO_FORMAT ")", "FORMAT"},
    {"no-audio", 0, 0, G_OPTION_ARG_NONE, &no_audio,
        "Disable audio (video only mode)", NULL},
    {NULL}
};

static void signal_handler(int signum)
{
    g_print("\nReceived signal %d, shutting down gracefully...\n", signum);
    if (pipeline_ctx) {
        quit_gst_pipeline_venccap_rtsp_loop_record(pipeline_ctx);
    }
}

int main(int argc, char *argv[])
{
    pipeline_venccap_rtsp_loop_record_params_t params = {0};
    GOptionContext *optctx;
    GError *error = NULL;
    int ret = 0;

    // Parse command line options
    optctx = g_option_context_new("- Test RTSP Server with Loop Recording\n\n"
        "This server creates multiple pipelines for example:\n"
        "  Pipeline 1: amba_venccap2 ! interpipesink (video src, always running)\n"
        "  Pipeline 2: alsasrc ! opusenc ! interpipesink (audio src, always running)\n"
        "  Pipeline 3: interpipesrc (video+audio) ! qtmux ! msplitmuxsink (loop recording, always running)\n"
        "  Pipeline 4: interpipesrc (video+audio) ! rtph264pay+rtpopuspay (RTSP streaming)");
    g_option_context_add_main_entries(optctx, entries, NULL);
    g_option_context_add_group(optctx, gst_init_get_option_group());
    if (!g_option_context_parse(optctx, &argc, &argv, &error)) {
        g_printerr("Error parsing options: %s\n", error->message);
        g_option_context_free(optctx);
        g_clear_error(&error);
        return -1;
    }
    g_option_context_free(optctx);

    // Set parameters from command line options
    params.rtsp_port = port;
    params.rtsp_mount_point = mount;
    params.output_file_path = output_file;
    params.max_files = max_files;
    params.max_size_time = max_size_time * 1000000000ULL; // convert to nanoseconds
    params.video_stream_id = video_stream_id;
    params.video_format = video_format;
    // Set audio_source_element to NULL to disable audio
    params.audio_source_element = no_audio ? NULL : "alsasrc";
    params.audio_encoder = NULL;
    params.audio_format = audio_format;
    // Use default interpipe names (NULL will use library defaults)
    params.interpipe_video_name = NULL;
    params.interpipe_audio_name = NULL;
    params.param_argc = argc;
    params.param_argv = argv;

    // Register signal handlers for graceful shutdown
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Create pipeline
    pipeline_ctx = create_gst_pipeline_venccap_rtsp_loop_record(&params);
    if (!pipeline_ctx) {
        g_printerr("Failed to create pipeline\n");
        return -1;
    }

    // Print status information
    g_print("\n=== RTSP Server with Loop Recording ===\n");
    g_print("RTSP stream ready at rtsp://127.0.0.1:%s%s\n", params.rtsp_port, params.rtsp_mount_point);
    g_print("Recording to: %s_%%08d.mp4\n", params.output_file_path);
    g_print("Max files: %d\n", params.max_files);
    g_print("Max size time: %llu ns\n", params.max_size_time);
    g_print("Video stream ID: %d\n", params.video_stream_id);
    g_print("Video format: %s\n", params.video_format);
    g_print("Audio: %s\n", no_audio ? "disabled" : "enabled");
    if (!no_audio) {
        g_print("Audio format: %s\n", params.audio_format);
    }
    g_print("\nPress Ctrl+C to stop\n\n");

    // Run pipeline
    ret = run_gst_pipeline_venccap_rtsp_loop_record(pipeline_ctx);
    if (ret != 0) {
        g_printerr("Failed to run pipeline\n");
        destroy_gst_pipeline_venccap_rtsp_loop_record(pipeline_ctx);
        pipeline_ctx = NULL;
        return -1;
    }

    // Cleanup
    destroy_gst_pipeline_venccap_rtsp_loop_record(pipeline_ctx);
    pipeline_ctx = NULL;

    return 0;
}

