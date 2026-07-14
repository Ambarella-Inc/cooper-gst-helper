/*
 * test_uri_dec_inference.c
 *
 * History:
 *    2025/12/23 [Yang Yu] - Created file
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
#include <string.h>

#include <gst/gst.h>
#include <glib.h>

#include "amba_gst_helper_if.h"

// default values

static char *uri = NULL;
static char *nn_model_path = NULL;
static char *nn_model_label_path = NULL;
static char *scaled_size = NULL;
static gint scaled_width = 0;
static gint scaled_height = 0;
static gboolean use_mlinference = FALSE;  // default use nnstreamer, mlinference not supported yet
static char *video_convert_element = "videoconvert";  // video convert element name
static char *uridecodebin_settings = NULL;
static char *source_settings = NULL;

// nnstreamer specific options
static char *tensor_filter_custom = NULL;
static char *tensor_decoder_mode = NULL;
static char *postp_type = NULL;           // option1: post-processing type, e.g., "amba_yolov5"
static char *output_resolution = NULL;    // option4: output resolution, e.g., "1280:720"
static char *input_resolution = NULL;     // option5: input resolution, e.g., "416:416"

static void *pipeline_ctx = NULL;
static volatile gboolean g_is_running = TRUE;

static GOptionEntry entries[] = {
    {"uri", 'u', 0, G_OPTION_ARG_STRING, &uri,
        "URI to stream (e.g., rtsp://host:port/path or file:///path/to/file)", "URI"},
    {"model", 'm', 0, G_OPTION_ARG_STRING, &nn_model_path,
        "Path to NN model file", "PATH"},
    {"label", 'l', 0, G_OPTION_ARG_STRING, &nn_model_label_path,
        "Path to NN model label file", "PATH"},
    {"scaled-size", 's', 0, G_OPTION_ARG_STRING, &scaled_size,
        "Scaled size in W:H format, enables videoscale", "W:H"},
    {"video-convert", 'c', 0, G_OPTION_ARG_STRING, &video_convert_element,
        "Video convert element name (default: \"videoconvert\"), output format: NV12", "NAME"},
    {"mlinference", 0, 0, G_OPTION_ARG_NONE, &use_mlinference,
        "Use mlinference instead of nnstreamer (NOT SUPPORTED YET)", NULL},
    {"uridecodebin-settings", 'U', 0, G_OPTION_ARG_STRING, &uridecodebin_settings,
        "uridecodebin properties (gst-launch style, e.g., \"buffer-size=4096\")", "SETTINGS"},
    {"source-settings", 'S', 0, G_OPTION_ARG_STRING, &source_settings,
        "Source element properties (gst-launch style, e.g., \"latency=100 protocols=tcp\")", "SETTINGS"},
    {"tensor-filter-custom", 'T', 0, G_OPTION_ARG_STRING, &tensor_filter_custom,
        "tensor_filter custom value", "VALUE"},
    {"tensor-decoder-mode", 'D', 0, G_OPTION_ARG_STRING, &tensor_decoder_mode,
        "tensor_decoder mode value (e.g., \"bounding_boxes_ori\")", "MODE"},
    {"postp-type", 'P', 0, G_OPTION_ARG_STRING, &postp_type,
        "Post-processing type (e.g., \"amba_yolov5\")", "TYPE"},
    {"output-resolution", 'O', 0, G_OPTION_ARG_STRING, &output_resolution,
        "Output resolution (e.g., \"1280:720\")", "W:H"},
    {"input-resolution", 'I', 0, G_OPTION_ARG_STRING, &input_resolution,
        "Input resolution (e.g., \"416:416\")", "W:H"},
    {NULL}
};

// max class id supported for statistics
#define MAX_CLASS_ID 256

// counters
static guint g_total_frame_count = 0;
static guint g_total_detection_count = 0;
static guint g_period_detection_count = 0;
static guint g_period_class_count[MAX_CLASS_ID] = {0};
static guint g_total_class_count[MAX_CLASS_ID] = {0};

// app sink callback - receives inference results
static int app_sink_callback(void *p_ctx,
    det_bbox_t *p_det_box,
    unsigned int num_det_box,
    unsigned char *p_seg,
    unsigned int seg_width,
    unsigned int seg_height)
{
    (void)p_ctx;
    (void)p_seg;
    (void)seg_width;
    (void)seg_height;

    if (!g_is_running) {
        return 0;
    }

    g_total_frame_count++;
    g_total_detection_count += num_det_box;
    g_period_detection_count += num_det_box;

    // count by class
    if (p_det_box) {
        for (unsigned int i = 0; i < num_det_box; i++) {
            int class_id = p_det_box[i].class_id;
            if (class_id >= 0 && class_id < MAX_CLASS_ID) {
                g_period_class_count[class_id]++;
                g_total_class_count[class_id]++;
            }
        }
    }

    // print detection count by class every 30 frames
    if (g_total_frame_count % 30 == 0) {
        g_print("Frame %u: %u detections in last 30 frames",
            g_total_frame_count, g_period_detection_count);

        // print class breakdown
        gboolean first = TRUE;
        for (int i = 0; i < MAX_CLASS_ID; i++) {
            if (g_period_class_count[i] > 0) {
                if (first) {
                    g_print(" [");
                    first = FALSE;
                } else {
                    g_print(", ");
                }
                g_print("class%d:%u", i, g_period_class_count[i]);
            }
        }
        if (!first) {
            g_print("]");
        }
        g_print("\n");

        // reset period counters
        g_period_detection_count = 0;
        memset(g_period_class_count, 0, sizeof(g_period_class_count));
    }

    return 0;
}

static void signal_handler(int signum)
{
    g_print("\nReceived signal %d, shutting down gracefully...\n", signum);
    g_is_running = FALSE;
    if (pipeline_ctx) {
        quit_gst_pipeline_uri_dec_inference(pipeline_ctx);
    }
}

static void print_usage_examples(void)
{
    g_print("\nExamples:\n");
    g_print("  # Basic usage (videoconvert enabled by default):\n");
    g_print("  %s -u rtsp://192.168.1.100:554/stream -m /path/to/model.bin \\\n", "test-uri-dec-inference");
    g_print("      -T \"in_name:images,out_name:output\" -P amba_yolov5\n\n");
    g_print("  # RTSP stream with low latency:\n");
    g_print("  %s -u rtsp://192.168.1.100:554/stream -m /path/to/model.bin \\\n", "test-uri-dec-inference");
    g_print("      -S \"latency=100 protocols=tcp\" \\\n");
    g_print("      -T \"in_name:images,out_name:output\" -P amba_yolov5\n\n");
    g_print("  # Local file with scaling:\n");
    g_print("  %s -u file:///path/to/video.mp4 -m /path/to/model.bin \\\n", "test-uri-dec-inference");
    g_print("      -s 640:640 -T \"in_name:images,out_name:output\" -P amba_yolov5\n\n");
    g_print("  # Full configuration:\n");
    g_print("  %s -u rtsp://host/stream -m /path/to/model.bin \\\n", "test-uri-dec-inference");
    g_print("      -s 416:416 \\\n");
    g_print("      -T \"in_name:images,out_name:1037+1017+997,in_data_fmt:0.0.8.0\" \\\n");
    g_print("      -D bounding_boxes_ori -P amba_yolov5 \\\n");
    g_print("      -O 1280:720 -I 416:416\n\n");
    g_print("  # Disable videoconvert:\n");
    g_print("  %s -u rtsp://host/stream -m /path/to/model.bin \\\n", "test-uri-dec-inference");
    g_print("      -c \"\" -T \"...\" -P amba_yolov5\n\n");
}

int main(int argc, char *argv[])
{
    pipeline_uri_dec_inference_params_t params = {0};
    GOptionContext *optctx;
    GError *error = NULL;
    int ret = 0;

    // Parse command line options
    optctx = g_option_context_new("- Test URI Decode Inference\n\n"
        "This test program processes video from URI (RTSP/file/http) through NN inference:\n"
        "  Pipeline: uridecodebin ! [videoconvert ! videoscale] ! nn_inference ! appsink\n");
    g_option_context_add_main_entries(optctx, entries, NULL);
    g_option_context_add_group(optctx, gst_init_get_option_group());
    if (!g_option_context_parse(optctx, &argc, &argv, &error)) {
        g_printerr("Error parsing options: %s\n", error->message);
        g_option_context_free(optctx);
        g_clear_error(&error);
        return -1;
    }
    g_option_context_free(optctx);

    // Check required parameters
    if (!uri) {
        g_printerr("Error: --uri option is required\n");
        print_usage_examples();
        return -1;
    }

    // Check mlinference mode (not supported yet)
    if (use_mlinference) {
        g_printerr("Error: --mlinference mode is NOT SUPPORTED YET, please use nnstreamer mode (default)\n");
        return -1;
    }

    // Parse scaled size (W:H format) if specified
    if (scaled_size) {
        if (sscanf(scaled_size, "%d:%d", &scaled_width, &scaled_height) != 2) {
            g_printerr("Error: Invalid scaled-size format '%s', expected W:H (e.g., 416:416)\n", scaled_size);
            return -1;
        }
    }

    // Validate nnstreamer mode parameters (default mode)
    if (!use_mlinference) {
        if (!tensor_filter_custom) {
            g_printerr("Warning: --tensor-filter-custom not specified for nnstreamer mode\n");
        }
        if (!tensor_decoder_mode) {
            tensor_decoder_mode = (char *)"bounding_boxes_ori";
            g_print("Using default tensor_decoder mode: %s\n", tensor_decoder_mode);
        }
    }

    // Set parameters (default is nnstreamer mode)
    params.use_nnstreamer = use_mlinference ? 0 : 1;
    params.video_convert_element_name = video_convert_element;  // NULL to disable convert
    params.scaled_width = scaled_width;   // 0 to disable scale
    params.scaled_height = scaled_height;
    params.nn_model_path = nn_model_path;
    params.nn_model_label_path = nn_model_label_path;
    params.uri = uri;
    params.uridecodebin_settings = uridecodebin_settings;
    params.source_settings = source_settings;

    // nnstreamer specific parameters
    params.tensor_filter_custom_value = tensor_filter_custom;
    params.tensor_decoder_mode_value = tensor_decoder_mode;
    params.tensor_decoder_option1_value = postp_type;         // post-processing type
    params.tensor_decoder_option4_value = output_resolution;  // output resolution
    params.tensor_decoder_option5_value = input_resolution;   // input resolution

    // Set callback
    params.f_app_sink_callback = app_sink_callback;
    params.p_app_sink_callback_ctx = NULL;

    // GStreamer init parameters
    params.param_argc = argc;
    params.param_argv = argv;

    // Register signal handlers for graceful shutdown
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Print configuration
    g_print("\n=== URI Decode Inference Test ===\n");
    g_print("URI: %s\n", params.uri);
    g_print("Mode: %s\n", params.use_nnstreamer ? "nnstreamer (tensor_filter)" : "ambagst (mlinference)");
    if (params.video_convert_element_name) {
        g_print("Video convert: %s (output: NV12)\n", params.video_convert_element_name);
    } else {
        g_print("Video convert: disabled\n");
    }
    if (params.scaled_width > 0 && params.scaled_height > 0) {
        g_print("Video scale: %dx%d\n", params.scaled_width, params.scaled_height);
    } else {
        g_print("Video scale: disabled\n");
    }
    if (params.nn_model_path) {
        g_print("Model: %s\n", params.nn_model_path);
    }
    if (params.uridecodebin_settings) {
        g_print("uridecodebin settings: %s\n", params.uridecodebin_settings);
    }
    if (params.source_settings) {
        g_print("Source settings: %s\n", params.source_settings);
    }
    g_print("\nPress Ctrl+C to stop\n\n");

    // Create pipeline
    pipeline_ctx = create_gst_pipeline_uri_dec_inference(&params);
    if (!pipeline_ctx) {
        g_printerr("Failed to create pipeline\n");
        return -1;
    }

    // Run pipeline
    ret = run_gst_pipeline_uri_dec_inference(pipeline_ctx);
    if (ret != 0) {
        g_printerr("Pipeline exited with error: %d\n", ret);
    }

    // Print summary
    g_print("\n=== Summary ===\n");
    g_print("Total frames processed: %u\n", g_total_frame_count);
    g_print("Total detections: %u\n", g_total_detection_count);
    if (g_total_frame_count > 0) {
        g_print("Average detections per frame: %.2f\n",
            (float)g_total_detection_count / g_total_frame_count);
    }

    // print detections by class
    g_print("Detections by class:\n");
    for (int i = 0; i < MAX_CLASS_ID; i++) {
        if (g_total_class_count[i] > 0) {
            g_print("  class %d: %u\n", i, g_total_class_count[i]);
        }
    }

    // Cleanup
    destroy_gst_pipeline_uri_dec_inference(pipeline_ctx);
    pipeline_ctx = NULL;

    return ret;
}

