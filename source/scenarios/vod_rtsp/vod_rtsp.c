/*
 * vod_rtsp.c
 *
 * History:
 *    2025/11/28 [Yang Yu] - created file
 *    2025/12/25 [Yang Yu] - added multi-file support with dynamic mount point addition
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
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <gst/gst.h>
#include <gst/rtsp-server/rtsp-server.h>

#include "amba_gst_helper_if.h"

// Maximum number of files that can be added
#define MAX_VOD_FILES 32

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
    GST_ERROR("Unknown video format: %s\n", format);
    return "unknown";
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
    GST_ERROR("Unknown video payloader: %s\n", format);
    return "unknown";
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
    GST_ERROR("Unknown audio parser: %s\n", format);
    return "unknown";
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
    GST_ERROR("Unknown audio payloader: %s\n", format);
    return "unknown";
}

// Per-file context for each mounted file
typedef struct {
    // File configuration
    char * file_path;                   // Original file path
    char * mount_point;                 // RTSP mount point

    // File descriptor for file protection
    int file_fd;                        // File descriptor (kept open to protect file)
    char * protected_file_path;         // Protected file path (/proc/self/fd/{fd})

    // Detected formats
    char * detected_video_format;       // "h264", "h265", "mjpeg", etc.
    char * detected_audio_format;       // "opus", "aac", etc.
    gboolean has_video;                 // Whether video stream exists
    gboolean has_audio;                 // Whether audio stream exists

    // RTSP factory for this file
    GstRTSPMediaFactory * rtsp_factory;

    // Valid flag
    gboolean valid;
} vod_file_ctx_t;

typedef struct {
    // Parameters (stored for later use in run)
    pipeline_vod_rtsp_params_t * params;

    // RTSP server (shared by all files)
    GstRTSPServer * rtsp_server;
    GstRTSPMountPoints * rtsp_mounts;
    gboolean server_attached;           // Whether server is attached to main context

    // Array of file contexts
    vod_file_ctx_t files[MAX_VOD_FILES];
    int file_count;

    // Mutex for thread-safe file operations
    GMutex files_mutex;

    // Main loop
    GMainLoop * main_loop;

    // Cleanup flag
    gboolean cleanup_done;

    // GStreamer initialized flag
    gboolean gst_initialized;
} pipeline_vod_rtsp_ctx_t;

// Temporary context for format detection callback
typedef struct {
    char * detected_video_format;
    char * detected_audio_format;
    gboolean has_video;
    gboolean has_audio;
    gboolean format_detection_done;
    GMutex format_detect_mutex;
    GCond format_detect_cond;
} format_detect_ctx_t;

// bus message callback
static void on_bus_message(GstBus * bus, GstMessage * message, gpointer user_data)
{
    (void)bus;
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

// detect codec from caps
static const char * __detect_codec_from_caps(GstCaps * caps)
{
    GstStructure * structure = gst_caps_get_structure(caps, 0);
    const gchar * name = gst_structure_get_name(structure);

    // Video format detection
    if (g_str_has_prefix(name, "video/")) {
        if (gst_structure_has_name(structure, "video/x-h264")) {
            return "h264";
        } else if (gst_structure_has_name(structure, "video/x-h265")) {
            return "h265";
        } else if (gst_structure_has_name(structure, "video/x-jpeg")) {
            return "mjpeg";
        }
        // Try to get from codec field
        const gchar * codec = gst_structure_get_string(structure, "codec");
        if (codec) {
            if (g_strcmp0(codec, "H264") == 0) return "h264";
            if (g_strcmp0(codec, "H265") == 0 || g_strcmp0(codec, "HEVC") == 0) return "h265";
            if (g_strcmp0(codec, "MJPG") == 0) return "mjpeg";
        }
    }
    // Audio format detection
    else if (g_str_has_prefix(name, "audio/")) {
        if (gst_structure_has_name(structure, "audio/x-opus")) {
            return "opus";
        } else if (gst_structure_has_name(structure, "audio/mpeg")) {
            return "aac";
        }
        // Try to get from codec field
        const gchar * codec = gst_structure_get_string(structure, "codec");
        if (codec) {
            if (g_strcmp0(codec, "OPUS") == 0) return "opus";
            if (g_strcmp0(codec, "AAC") == 0 || g_strcmp0(codec, "MPEG4-GENERIC") == 0) return "aac";
        }
    }
    return NULL;
}

// pad-added callback for format detection
static void __on_pad_added_detect(GstElement * element, GstPad * pad, gpointer user_data)
{
    (void)element;
    format_detect_ctx_t * detect_ctx = (format_detect_ctx_t *) user_data;
    GstCaps * caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        caps = gst_pad_query_caps(pad, NULL);
    }

    const char * format = __detect_codec_from_caps(caps);
    GstStructure * structure = gst_caps_get_structure(caps, 0);
    const gchar * stream_id = gst_pad_get_stream_id(pad);

    // Determine if it's video or audio (by stream-id or caps)
    gboolean is_video = (stream_id && g_str_has_prefix(stream_id, "video")) ||
                        g_str_has_prefix(gst_structure_get_name(structure), "video/");

    g_mutex_lock(&detect_ctx->format_detect_mutex);

    if (format) {
        if (is_video) {
            if (!detect_ctx->detected_video_format) {
                detect_ctx->detected_video_format = g_strdup(format);
                detect_ctx->has_video = TRUE;
                GST_INFO("Detected video format: %s", format);
            }
        } else {
            if (!detect_ctx->detected_audio_format) {
                detect_ctx->detected_audio_format = g_strdup(format);
                detect_ctx->has_audio = TRUE;
                GST_INFO("Detected audio format: %s", format);
            }
        }
    }

    // Signal when video is detected
    if (detect_ctx->has_video && !detect_ctx->format_detection_done) {
        g_cond_signal(&detect_ctx->format_detect_cond);
    }

    g_mutex_unlock(&detect_ctx->format_detect_mutex);

    if (stream_id) {
        g_free((gpointer)stream_id);
    }
    if (caps) {
        gst_caps_unref(caps);
    }
}

// open file with file descriptor for protection
// Returns protected file path via /proc/self/fd/{fd}
static int __open_file_with_fd(const char * file_path, int * p_fd, char ** p_protected_path)
{
    if (!file_path || !p_fd || !p_protected_path) {
        GST_ERROR("Invalid parameters for __open_file_with_fd\n");
        return -1;
    }

    // Check if file exists
    if (access(file_path, F_OK) != 0) {
        GST_ERROR("File does not exist: %s\n", file_path);
        return -1;
    }

    // Open file with read-only mode
    *p_fd = open(file_path, O_RDONLY);
    if (*p_fd < 0) {
        GST_ERROR("Failed to open file: %s\n", file_path);
        return -1;
    }

    // Create protected file path using /proc/self/fd/{fd}
    // This allows access to the file even if the original file is deleted
    *p_protected_path = g_strdup_printf("/proc/self/fd/%d", *p_fd);
    if (!*p_protected_path) {
        GST_ERROR("Failed to create protected file path\n");
        close(*p_fd);
        *p_fd = -1;
        return -1;
    }

    GST_INFO("File opened with FD: %d, protected path: %s\n", *p_fd, *p_protected_path);
    return 0;
}

// Detect format from file
static int __detect_file_format(const char * protected_file_path,
    char ** p_video_format, char ** p_audio_format,
    gboolean * p_has_video, gboolean * p_has_audio)
{
    GstElement * detect_pipeline = NULL;
    GstElement * qtdemux = NULL;
    GstBus * bus = NULL;
    gchar * launch_line = NULL;
    format_detect_ctx_t detect_ctx = {0};
    GstStateChangeReturn ret;
    gint64 timeout_time;
    int result = -1;

    // Initialize detection context
    g_mutex_init(&detect_ctx.format_detect_mutex);
    g_cond_init(&detect_ctx.format_detect_cond);

    // Create format detection pipeline
    launch_line = g_strdup_printf("filesrc location=%s ! qtdemux name=demux", protected_file_path);
    detect_pipeline = gst_parse_launch(launch_line, NULL);
    g_free(launch_line);

    if (!detect_pipeline) {
        GST_ERROR("Failed to create detect pipeline\n");
        goto cleanup;
    }

    // Get qtdemux element and connect pad-added signal
    qtdemux = gst_bin_get_by_name(GST_BIN(detect_pipeline), "demux");
    if (!qtdemux) {
        GST_ERROR("Failed to get qtdemux element\n");
        goto cleanup;
    }

    g_signal_connect(qtdemux, "pad-added", G_CALLBACK(__on_pad_added_detect), &detect_ctx);
    gst_object_unref(qtdemux);
    qtdemux = NULL;

    // Setup bus message handler
    bus = gst_pipeline_get_bus(GST_PIPELINE(detect_pipeline));
    gst_bus_add_signal_watch(bus);
    g_signal_connect(bus, "message", G_CALLBACK(on_bus_message), detect_pipeline);
    g_object_unref(bus);
    bus = NULL;

    // Start detect pipeline
    ret = gst_element_set_state(detect_pipeline, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        GST_ERROR("Failed to start detect pipeline\n");
        goto cleanup;
    }

    // Wait for format detection
    g_mutex_lock(&detect_ctx.format_detect_mutex);

    // Calculate timeout (5 seconds)
    timeout_time = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND;
    while (!detect_ctx.has_video) {
        if (!g_cond_wait_until(&detect_ctx.format_detect_cond, &detect_ctx.format_detect_mutex, timeout_time)) {
            if (detect_ctx.has_video) {
                break;
            } else {
                GST_ERROR("Format detection timeout and no video detected\n");
                g_mutex_unlock(&detect_ctx.format_detect_mutex);
                goto cleanup;
            }
        }
    }

    // Wait a bit more for audio pad
    gint64 audio_wait_timeout = g_get_monotonic_time() + 500 * 1000;
    while (!detect_ctx.has_audio && g_get_monotonic_time() < audio_wait_timeout) {
        gint64 remaining = audio_wait_timeout - g_get_monotonic_time();
        if (remaining > 0) {
            g_cond_wait_until(&detect_ctx.format_detect_cond, &detect_ctx.format_detect_mutex, audio_wait_timeout);
        } else {
            break;
        }
    }

    detect_ctx.format_detection_done = TRUE;
    g_mutex_unlock(&detect_ctx.format_detect_mutex);

    // Copy results
    *p_video_format = detect_ctx.detected_video_format;
    *p_audio_format = detect_ctx.detected_audio_format;
    *p_has_video = detect_ctx.has_video;
    *p_has_audio = detect_ctx.has_audio;

    // Clear pointers so they won't be freed in cleanup
    detect_ctx.detected_video_format = NULL;
    detect_ctx.detected_audio_format = NULL;

    result = 0;

cleanup:
    // Stop and cleanup detect pipeline
    if (detect_pipeline) {
        gst_element_set_state(detect_pipeline, GST_STATE_NULL);
        gst_object_unref(detect_pipeline);
    }
    if (qtdemux) {
        gst_object_unref(qtdemux);
    }
    if (detect_ctx.detected_video_format) {
        g_free(detect_ctx.detected_video_format);
    }
    if (detect_ctx.detected_audio_format) {
        g_free(detect_ctx.detected_audio_format);
    }
    g_mutex_clear(&detect_ctx.format_detect_mutex);
    g_cond_clear(&detect_ctx.format_detect_cond);

    return result;
}

// Create RTSP factory for a file and add to mount points
static int __add_file_to_mount_points(
    pipeline_vod_rtsp_ctx_t * thiz,
    vod_file_ctx_t * file_ctx)
{
    gchar *rtsp_launch_line;
    const char * video_parser;
    const char * video_payloader;
    const char * audio_parser;
    const char * audio_payloader;

    if (!file_ctx->has_video) {
        GST_ERROR("No video stream detected for file: %s\n", file_ctx->file_path);
        return -1;
    }

    // Get parsers and payloaders based on detected format
    video_parser = get_video_parser(file_ctx->detected_video_format);
    video_payloader = get_video_payloader(file_ctx->detected_video_format);

    if (!video_parser || strcmp(video_parser, "unknown") == 0) {
        GST_ERROR("Invalid or unknown video parser for file: %s\n", file_ctx->file_path);
        return -1;
    }
    if (!video_payloader || strcmp(video_payloader, "unknown") == 0) {
        GST_ERROR("Invalid or unknown video payloader for file: %s\n", file_ctx->file_path);
        return -1;
    }

    if (file_ctx->has_audio && file_ctx->detected_audio_format) {
        audio_parser = get_audio_parser(file_ctx->detected_audio_format, NULL);
        audio_payloader = get_audio_payloader(file_ctx->detected_audio_format, NULL);

        if (!audio_parser || strcmp(audio_parser, "unknown") == 0) {
            GST_ERROR("Invalid or unknown audio parser for file: %s\n", file_ctx->file_path);
            return -1;
        }
        if (!audio_payloader || strcmp(audio_payloader, "unknown") == 0) {
            GST_ERROR("Invalid or unknown audio payloader for file: %s\n", file_ctx->file_path);
            return -1;
        }
    } else {
        audio_parser = NULL;
        audio_payloader = NULL;
    }

    // Create factory for this file
    file_ctx->rtsp_factory = gst_rtsp_media_factory_new();
    if (!file_ctx->rtsp_factory) {
        GST_ERROR("Failed to create RTSP media factory for file: %s\n", file_ctx->file_path);
        return -1;
    }

    // Build RTSP launch line
    if (strcmp(video_parser, "identity") == 0) {
        if (file_ctx->has_audio && audio_parser && audio_payloader) {
            rtsp_launch_line = g_strdup_printf(
                "( "
                "filesrc location=%s ! qtdemux name=demux "
                "demux.video_%d ! queue ! "
                "%s name=pay0 pt=96 "
                "demux.audio_%d ! queue ! %s ! "
                "%s name=pay1 pt=97 "
                ")", file_ctx->protected_file_path, 0, video_payloader,
                0, audio_parser, audio_payloader);
        } else {
            rtsp_launch_line = g_strdup_printf(
                "( "
                "filesrc location=%s ! qtdemux name=demux "
                "demux.video_%d ! queue ! "
                "%s name=pay0 pt=96 "
                ")", file_ctx->protected_file_path, 0, video_payloader);
        }
    } else {
        if (file_ctx->has_audio && audio_parser && audio_payloader) {
            rtsp_launch_line = g_strdup_printf(
                "( "
                "filesrc location=%s ! qtdemux name=demux "
                "demux.video_%d ! queue ! %s ! "
                "%s name=pay0 pt=96 "
                "demux.audio_%d ! queue ! %s ! "
                "%s name=pay1 pt=97 "
                ")", file_ctx->protected_file_path, 0, video_parser, video_payloader,
                0, audio_parser, audio_payloader);
        } else {
            rtsp_launch_line = g_strdup_printf(
                "( "
                "filesrc location=%s ! qtdemux name=demux "
                "demux.video_%d ! queue ! %s ! "
                "%s name=pay0 pt=96 "
                ")", file_ctx->protected_file_path, 0, video_parser, video_payloader);
        }
    }

    gst_rtsp_media_factory_set_launch(file_ctx->rtsp_factory, rtsp_launch_line);
    g_free(rtsp_launch_line);
    gst_rtsp_media_factory_set_shared(file_ctx->rtsp_factory, TRUE);

    // Add factory to mount points
    gst_rtsp_mount_points_add_factory(thiz->rtsp_mounts, file_ctx->mount_point, file_ctx->rtsp_factory);

    g_print("Added file to RTSP: rtsp://127.0.0.1:%s%s (file: %s, video: %s, audio: %s)\n",
        thiz->params->rtsp_port, file_ctx->mount_point, file_ctx->file_path,
        file_ctx->detected_video_format ? file_ctx->detected_video_format : "none",
        file_ctx->detected_audio_format ? file_ctx->detected_audio_format : "none");

    return 0;
}

// Create RTSP server (without any mount points)
static int __create_rtsp_server(pipeline_vod_rtsp_ctx_t * thiz)
{
    // Create server instance
    thiz->rtsp_server = gst_rtsp_server_new();
    if (!thiz->rtsp_server) {
        GST_ERROR("Failed to create RTSP server\n");
        return -1;
    }

    g_object_set(thiz->rtsp_server, "service", thiz->params->rtsp_port, NULL);

    // Get mount points (keep reference for adding files later)
    thiz->rtsp_mounts = gst_rtsp_server_get_mount_points(thiz->rtsp_server);
    if (!thiz->rtsp_mounts) {
        GST_ERROR("Failed to get RTSP mount points\n");
        g_object_unref(thiz->rtsp_server);
        thiz->rtsp_server = NULL;
        return -1;
    }

    g_print("RTSP server created on port %s\n", thiz->params->rtsp_port);
    return 0;
}

// Cleanup a single file context
static void __cleanup_file_ctx(vod_file_ctx_t * file_ctx)
{
    if (!file_ctx || !file_ctx->valid) {
        return;
    }

    if (file_ctx->file_path) {
        g_free(file_ctx->file_path);
        file_ctx->file_path = NULL;
    }

    if (file_ctx->mount_point) {
        g_free(file_ctx->mount_point);
        file_ctx->mount_point = NULL;
    }

    if (file_ctx->file_fd >= 0) {
        close(file_ctx->file_fd);
        file_ctx->file_fd = -1;
    }

    if (file_ctx->protected_file_path) {
        g_free(file_ctx->protected_file_path);
        file_ctx->protected_file_path = NULL;
    }

    if (file_ctx->detected_video_format) {
        g_free(file_ctx->detected_video_format);
        file_ctx->detected_video_format = NULL;
    }

    if (file_ctx->detected_audio_format) {
        g_free(file_ctx->detected_audio_format);
        file_ctx->detected_audio_format = NULL;
    }

    // Note: rtsp_factory is owned by mount_points after adding, don't unref here

    file_ctx->valid = FALSE;
}

// Cleanup all resources (caller must hold files_mutex OR ensure single-threaded access)
static void __cleanup_all_unlocked(pipeline_vod_rtsp_ctx_t * thiz)
{
    if (thiz->cleanup_done) {
        return;
    }
    thiz->cleanup_done = TRUE;

    // Cleanup all file contexts
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        __cleanup_file_ctx(&thiz->files[i]);
    }
    thiz->file_count = 0;

    // Cleanup RTSP resources
    if (thiz->rtsp_mounts) {
        g_object_unref(thiz->rtsp_mounts);
        thiz->rtsp_mounts = NULL;
    }

    if (thiz->rtsp_server) {
        g_object_unref(thiz->rtsp_server);
        thiz->rtsp_server = NULL;
    }

    // Free params
    if (thiz->params) {
        free(thiz->params);
        thiz->params = NULL;
    }
}

// Thread-safe cleanup wrapper
static void __cleanup_all(pipeline_vod_rtsp_ctx_t * thiz)
{
    g_mutex_lock(&thiz->files_mutex);
    __cleanup_all_unlocked(thiz);
    g_mutex_unlock(&thiz->files_mutex);
}

void * create_gst_pipeline_vod_rtsp(pipeline_vod_rtsp_params_t * p_param)
{
    pipeline_vod_rtsp_ctx_t * thiz = NULL;

    // Basic parameters check
    if (!p_param) {
        g_printerr("error: null p_param\n");
        return NULL;
    }

    if (!p_param->rtsp_port) {
        g_printerr("error: null rtsp_port\n");
        return NULL;
    }

    // Allocate context
    thiz = (pipeline_vod_rtsp_ctx_t *) malloc(sizeof(pipeline_vod_rtsp_ctx_t));
    if (!thiz) {
        g_printerr("create context failed\n");
        return NULL;
    }
    memset(thiz, 0x0, sizeof(*thiz));

    // Initialize file contexts
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        thiz->files[i].file_fd = -1;
        thiz->files[i].valid = FALSE;
    }

    // Store params in context (make a copy)
    thiz->params = (pipeline_vod_rtsp_params_t *)
        malloc(sizeof(pipeline_vod_rtsp_params_t));
    if (!thiz->params) {
        g_printerr("create params copy failed\n");
        free(thiz);
        return NULL;
    }
    memcpy(thiz->params, p_param, sizeof(pipeline_vod_rtsp_params_t));

    // Set loglevel
    if (!gst_debug_is_active()) {
        gst_debug_set_active(TRUE);
        gst_debug_set_default_threshold(GST_LEVEL_ERROR);
    }

    // Initialize gstreamer
    gst_init(&p_param->param_argc, &p_param->param_argv);
    thiz->gst_initialized = TRUE;

    // Initialize mutex
    g_mutex_init(&thiz->files_mutex);

    // Create RTSP server
    if (__create_rtsp_server(thiz) != 0) {
        g_printerr("Failed to create RTSP server\n");
        g_mutex_clear(&thiz->files_mutex);
        free(thiz->params);
        free(thiz);
        return NULL;
    }

    // Backward compatibility: if file_path is provided, add it automatically
    if (p_param->file_path && p_param->rtsp_mount_point) {
        vod_rtsp_file_config_t file_config = {0};
        file_config.file_path = p_param->file_path;
        file_config.mount_point = p_param->rtsp_mount_point;
        file_config.auto_detect_format = p_param->auto_detect_format;
        file_config.video_format = p_param->video_format;
        file_config.audio_format = p_param->audio_format;

        if (add_file_to_vod_rtsp(thiz, &file_config) != 0) {
            g_printerr("Failed to add initial file\n");
            __cleanup_all(thiz);
            g_mutex_clear(&thiz->files_mutex);
            free(thiz);
            return NULL;
        }
    }

    return thiz;
}

int add_file_to_vod_rtsp(void * p_ctx, vod_rtsp_file_config_t * file_config)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;
    vod_file_ctx_t temp_ctx = {0};
    int ret = -1;
    int slot = -1;

    if (!thiz || !file_config) {
        g_printerr("error: null parameters\n");
        return -1;
    }

    if (!file_config->file_path) {
        g_printerr("error: null file_path\n");
        return -1;
    }

    if (!file_config->mount_point) {
        g_printerr("error: null mount_point\n");
        return -1;
    }

    // Initialize temp context
    temp_ctx.file_fd = -1;
    temp_ctx.file_path = g_strdup(file_config->file_path);
    temp_ctx.mount_point = g_strdup(file_config->mount_point);

    // Open file with FD for protection (done outside lock - file I/O)
    ret = __open_file_with_fd(file_config->file_path, &temp_ctx.file_fd, &temp_ctx.protected_file_path);
    if (ret != 0) {
        g_printerr("Failed to open file: %s\n", file_config->file_path);
        __cleanup_file_ctx(&temp_ctx);
        return -1;
    }

    // Detect or set format (done outside lock - can take several seconds)
    // auto_detect_format: 0 = auto detect, 1 = manual
    if (file_config->auto_detect_format == 0) {
        // Auto detect format
        ret = __detect_file_format(temp_ctx.protected_file_path,
            &temp_ctx.detected_video_format, &temp_ctx.detected_audio_format,
            &temp_ctx.has_video, &temp_ctx.has_audio);
        if (ret != 0) {
            g_printerr("Failed to detect format for file: %s\n", file_config->file_path);
            __cleanup_file_ctx(&temp_ctx);
            return -1;
        }
    } else {
        // Manual format
        if (!file_config->video_format) {
            g_printerr("error: manual format mode requires video_format\n");
            __cleanup_file_ctx(&temp_ctx);
            return -1;
        }
        temp_ctx.detected_video_format = g_strdup(file_config->video_format);
        temp_ctx.has_video = TRUE;
        if (file_config->audio_format) {
            temp_ctx.detected_audio_format = g_strdup(file_config->audio_format);
            temp_ctx.has_audio = TRUE;
        }
    }

    // Now take the lock for array operations
    g_mutex_lock(&thiz->files_mutex);

    // Check if cleanup is in progress
    if (thiz->cleanup_done) {
        g_printerr("error: server is shutting down\n");
        g_mutex_unlock(&thiz->files_mutex);
        __cleanup_file_ctx(&temp_ctx);
        return -1;
    }

    // Find empty slot
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        if (!thiz->files[i].valid) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        g_printerr("error: maximum number of files (%d) reached\n", MAX_VOD_FILES);
        g_mutex_unlock(&thiz->files_mutex);
        __cleanup_file_ctx(&temp_ctx);
        return -1;
    }

    // Check for duplicate mount point
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        if (thiz->files[i].valid && thiz->files[i].mount_point &&
            strcmp(thiz->files[i].mount_point, file_config->mount_point) == 0) {
            g_printerr("error: mount point %s already exists\n", file_config->mount_point);
            g_mutex_unlock(&thiz->files_mutex);
            __cleanup_file_ctx(&temp_ctx);
            return -1;
        }
    }

    // Copy temp context to slot
    thiz->files[slot] = temp_ctx;

    // Add to mount points (GStreamer operations are thread-safe)
    ret = __add_file_to_mount_points(thiz, &thiz->files[slot]);
    if (ret != 0) {
        g_printerr("Failed to add file to mount points: %s\n", file_config->file_path);
        __cleanup_file_ctx(&thiz->files[slot]);
        g_mutex_unlock(&thiz->files_mutex);
        return -1;
    }

    thiz->files[slot].valid = TRUE;
    thiz->file_count++;

    g_mutex_unlock(&thiz->files_mutex);
    return 0;
}

int remove_file_from_vod_rtsp(void * p_ctx, const char * mount_point)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz || !mount_point) {
        g_printerr("error: null parameters\n");
        return -1;
    }

    g_mutex_lock(&thiz->files_mutex);

    // Find the file with this mount point
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        if (thiz->files[i].valid && thiz->files[i].mount_point &&
            strcmp(thiz->files[i].mount_point, mount_point) == 0) {

            // Remove from mount points
            gst_rtsp_mount_points_remove_factory(thiz->rtsp_mounts, mount_point);

            // Cleanup file context (each mount point has its own fd,
            // so closing it only affects this stream, not others using the same file)
            __cleanup_file_ctx(&thiz->files[i]);
            thiz->file_count--;

            g_print("Removed mount point: %s\n", mount_point);
            g_mutex_unlock(&thiz->files_mutex);
            return 0;
        }
    }

    g_printerr("error: mount point %s not found\n", mount_point);
    g_mutex_unlock(&thiz->files_mutex);
    return -1;
}

int get_vod_rtsp_stream_count(void * p_ctx)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz) {
        return 0;
    }

    g_mutex_lock(&thiz->files_mutex);
    int count = thiz->file_count;
    g_mutex_unlock(&thiz->files_mutex);

    return count;
}

int get_vod_rtsp_stream_info(void * p_ctx, int index, vod_rtsp_stream_info_t * info)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz || !info || index < 0) {
        return -1;
    }

    // Initialize output
    memset(info, 0, sizeof(*info));

    g_mutex_lock(&thiz->files_mutex);

    // Find the nth valid file
    int found = 0;
    for (int i = 0; i < MAX_VOD_FILES; i++) {
        if (thiz->files[i].valid) {
            if (found == index) {
                // Copy strings to avoid dangling pointers
                info->mount_point = g_strdup(thiz->files[i].mount_point);
                info->file_path = g_strdup(thiz->files[i].file_path);
                info->video_format = thiz->files[i].detected_video_format ?
                    g_strdup(thiz->files[i].detected_video_format) : NULL;
                info->audio_format = thiz->files[i].detected_audio_format ?
                    g_strdup(thiz->files[i].detected_audio_format) : NULL;
                g_mutex_unlock(&thiz->files_mutex);
                return 0;
            }
            found++;
        }
    }

    g_mutex_unlock(&thiz->files_mutex);
    return -1;
}

void free_vod_rtsp_stream_info(vod_rtsp_stream_info_t * info)
{
    if (!info) {
        return;
    }
    if (info->mount_point) {
        g_free(info->mount_point);
        info->mount_point = NULL;
    }
    if (info->file_path) {
        g_free(info->file_path);
        info->file_path = NULL;
    }
    if (info->video_format) {
        g_free(info->video_format);
        info->video_format = NULL;
    }
    if (info->audio_format) {
        g_free(info->audio_format);
        info->audio_format = NULL;
    }
}

int run_gst_pipeline_vod_rtsp(void * p_ctx)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz) {
        g_printerr("error: null params\n");
        return -1;
    }

    if (!thiz->rtsp_server) {
        g_printerr("error: RTSP server not created\n");
        return -1;
    }

    // Attach server to default maincontext (if not already attached)
    if (!thiz->server_attached) {
        if (gst_rtsp_server_attach(thiz->rtsp_server, NULL) == 0) {
            GST_ERROR("Failed to attach RTSP server\n");
            return -1;
        }
        thiz->server_attached = TRUE;
        g_print("RTSP server started at rtsp://127.0.0.1:%s\n", thiz->params->rtsp_port);
    }

    // Create and run main loop
    thiz->main_loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(thiz->main_loop);

    return 0;
}

int quit_gst_pipeline_vod_rtsp(void * p_ctx)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz) {
        g_printerr("error: null params\n");
        return -1;
    }

    // Cleanup resources
    __cleanup_all(thiz);

    // Trigger exit
    if (thiz->main_loop) {
        g_main_loop_quit(thiz->main_loop);
    }

    return 0;
}

void destroy_gst_pipeline_vod_rtsp(void * p_ctx)
{
    pipeline_vod_rtsp_ctx_t * thiz = (pipeline_vod_rtsp_ctx_t *) p_ctx;

    if (!thiz) {
        g_printerr("error: null params\n");
        return;
    }

    // Cleanup if not already done
    __cleanup_all(thiz);

    // Cleanup mutex
    g_mutex_clear(&thiz->files_mutex);

    // Cleanup main loop
    if (thiz->main_loop) {
        g_main_loop_unref(thiz->main_loop);
        thiz->main_loop = NULL;
    }

    free(thiz);
}
