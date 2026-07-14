/*
 * test_vod_rtsp.c
 *
 * History:
 *    2025/11/28 [Yang Yu] - Created file
 *    2025/12/25 [Yang Yu] - Added multi-file support with per-file format config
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
#include <glib-unix.h>

#include "amba_gst_helper_if.h"

#define DEFAULT_RTSP_PORT "8554"

static char *port = (char *) DEFAULT_RTSP_PORT;
static gboolean interactive_mode = FALSE;

// Multi-file support: array of file config strings
static char **add_files = NULL;

static void *pipeline_ctx = NULL;
static int auto_mount_index = 0;

static GOptionEntry entries[] = {
    {"port", 'p', 0, G_OPTION_ARG_STRING, &port,
        "Port to listen on (default: " DEFAULT_RTSP_PORT ")", "PORT"},
    {"add", 'A', 0, G_OPTION_ARG_STRING_ARRAY, &add_files,
        "Add file (format: FILE[:/MOUNT][:VIDEO_FMT][:AUDIO_FMT])", "CONFIG"},
    {"interactive", 'i', 0, G_OPTION_ARG_NONE, &interactive_mode,
        "Enable interactive mode (add/remove files at runtime)", NULL},
    {NULL}
};

static void signal_handler(int signum)
{
    g_print("\nReceived signal %d, shutting down gracefully...\n", signum);
    if (pipeline_ctx) {
        quit_gst_pipeline_vod_rtsp(pipeline_ctx);
    }
}

// Parsed file configuration
typedef struct {
    char *file_path;
    char *mount_point;
    char *video_format;   // NULL = auto detect
    char *audio_format;   // NULL = auto detect or no audio
} parsed_file_config_t;

// Check if string is a valid video format
static gboolean is_video_format(const char *str)
{
    return str && (strcmp(str, "h264") == 0 ||
                   strcmp(str, "h265") == 0 ||
                   strcmp(str, "hevc") == 0 ||
                   strcmp(str, "mjpeg") == 0 ||
                   strcmp(str, "jpeg") == 0);
}

// Check if string is a valid audio format
static gboolean is_audio_format(const char *str)
{
    return str && (strcmp(str, "opus") == 0 ||
                   strcmp(str, "aac") == 0);
}

// Parse file config string
// Smart format detection based on field content:
//   - Field starting with '/' is a mount point
//   - Field matching video format (h264/h265/mjpeg) is video format
//   - Field matching audio format (opus/aac) is audio format
//
// Supported formats:
//   FILE                                - auto detect, auto mount
//   FILE:/MOUNT                         - auto detect, explicit mount
//   FILE:VIDEO_FMT                      - manual video, auto mount
//   FILE:VIDEO_FMT:AUDIO_FMT            - manual video+audio, auto mount
//   FILE:/MOUNT:VIDEO_FMT               - manual video, explicit mount
//   FILE:/MOUNT:VIDEO_FMT:AUDIO_FMT     - manual video+audio, explicit mount
static int parse_file_config(const char *str, int index, parsed_file_config_t *config)
{
    char *str_copy = g_strdup(str);
    char *saveptr = NULL;
    char *token;
    char *tokens[5] = {NULL};  // Max 4 tokens + NULL
    int token_count = 0;

    memset(config, 0, sizeof(*config));

    // Tokenize the string
    token = strtok_r(str_copy, ":", &saveptr);
    while (token != NULL && token_count < 4) {
        tokens[token_count++] = token;
        token = strtok_r(NULL, ":", &saveptr);
    }

    if (token_count == 0) {
        g_printerr("Invalid config string: %s\n", str);
        g_free(str_copy);
        return -1;
    }

    // First token is always file path
    config->file_path = g_strdup(tokens[0]);

    // Parse remaining tokens based on content
    int idx = 1;

    // Check if second token is mount point (starts with '/')
    if (idx < token_count && tokens[idx][0] == '/') {
        config->mount_point = g_strdup(tokens[idx]);
        idx++;
    }

    // Check for video format
    if (idx < token_count && is_video_format(tokens[idx])) {
        config->video_format = g_strdup(tokens[idx]);
        idx++;
    }

    // Check for audio format
    if (idx < token_count && is_audio_format(tokens[idx])) {
        config->audio_format = g_strdup(tokens[idx]);
        idx++;
    }

    // Check for unexpected extra tokens
    if (idx < token_count) {
        g_printerr("Unknown token '%s' in config: %s\n", tokens[idx], str);
        g_printerr("Expected format: FILE[:/MOUNT][:VIDEO_FMT][:AUDIO_FMT]\n");
        g_free(str_copy);
        g_free(config->file_path);
        if (config->mount_point) g_free(config->mount_point);
        if (config->video_format) g_free(config->video_format);
        if (config->audio_format) g_free(config->audio_format);
        return -1;
    }

    g_free(str_copy);

    // Auto-generate mount point if not specified
    if (!config->mount_point) {
        config->mount_point = g_strdup_printf("/video%d", index);
    }

    return 0;
}

// Free parsed config
static void free_file_config(parsed_file_config_t *config)
{
    if (config->file_path) g_free(config->file_path);
    if (config->mount_point) g_free(config->mount_point);
    if (config->video_format) g_free(config->video_format);
    if (config->audio_format) g_free(config->audio_format);
    memset(config, 0, sizeof(*config));
}

// Print available streams (using library query API)
static void print_streams(void)
{
    int count = get_vod_rtsp_stream_count(pipeline_ctx);
    g_print("\nAvailable streams (%d):\n", count);

    for (int i = 0; i < count; i++) {
        vod_rtsp_stream_info_t info;
        if (get_vod_rtsp_stream_info(pipeline_ctx, i, &info) == 0) {
            g_print("  rtsp://127.0.0.1:%s%s\n", port, info.mount_point);
            g_print("    File: %s\n", info.file_path);
            if (info.video_format) {
                g_print("    Format: video=%s, audio=%s\n",
                        info.video_format,
                        info.audio_format ? info.audio_format : "none");
            } else {
                g_print("    Format: AUTO\n");
            }
            free_vod_rtsp_stream_info(&info);
        }
    }

    if (count == 0) {
        g_print("  (none)\n");
    }
    g_print("\n");
}

// Interactive mode: stdin callback
static gboolean stdin_callback(GIOChannel *channel, GIOCondition cond, gpointer data)
{
    (void)data;
    (void)cond;

    gchar *line = NULL;
    gsize len;
    GIOStatus status = g_io_channel_read_line(channel, &line, &len, NULL, NULL);

    if (status != G_IO_STATUS_NORMAL || !line) {
        if (status == G_IO_STATUS_EOF) {
            g_print("\nEOF, exiting...\n");
            quit_gst_pipeline_vod_rtsp(pipeline_ctx);
        }
        return TRUE;
    }

    g_strchomp(line);  // Remove trailing newline

    if (g_str_has_prefix(line, "add ")) {
        // Parse and add file
        parsed_file_config_t parsed = {0};
        if (parse_file_config(line + 4, auto_mount_index, &parsed) == 0) {
            vod_rtsp_file_config_t cfg = {0};
            cfg.file_path = parsed.file_path;
            cfg.mount_point = parsed.mount_point;
            cfg.auto_detect_format = parsed.video_format ? 1 : 0;
            cfg.video_format = parsed.video_format;
            cfg.audio_format = parsed.audio_format;

            if (add_file_to_vod_rtsp(pipeline_ctx, &cfg) == 0) {
                auto_mount_index++;
                print_streams();
            } else {
                g_print("FAILED: Could not add file\n");
            }
            free_file_config(&parsed);
        }
    } else if (g_str_has_prefix(line, "remove ")) {
        // Remove mount point
        const char *mount = line + 7;
        if (remove_file_from_vod_rtsp(pipeline_ctx, mount) == 0) {
            print_streams();
        } else {
            g_print("FAILED: Could not remove %s\n", mount);
        }
    } else if (strcmp(line, "list") == 0) {
        print_streams();
    } else if (strcmp(line, "quit") == 0 || strcmp(line, "exit") == 0) {
        g_print("Exiting...\n");
        quit_gst_pipeline_vod_rtsp(pipeline_ctx);
    } else if (strcmp(line, "help") == 0) {
        g_print("Commands:\n");
        g_print("  add FILE[:/MOUNT][:VIDEO_FMT][:AUDIO_FMT]\n");
        g_print("  remove /MOUNT\n");
        g_print("  list\n");
        g_print("  quit\n");
    } else if (strlen(line) > 0) {
        g_print("Unknown command. Type 'help' for usage.\n");
    }

    g_print("> ");
    fflush(stdout);
    g_free(line);
    return TRUE;
}

int main(int argc, char *argv[])
{
    pipeline_vod_rtsp_params_t params = {0};
    GOptionContext *optctx;
    GError *error = NULL;
    int ret = 0;
    int add_file_count = 0;

    // Parse command line options
    optctx = g_option_context_new("- Test VOD RTSP Streaming\n\n"
        "This server streams MP4 files over RTSP.\n\n"
        "File config format (smart parsing - order matters, but mount point is optional):\n"
        "  FILE                              - auto detect, auto mount (/video0, /video1...)\n"
        "  FILE:/MOUNT                       - auto detect, explicit mount point\n"
        "  FILE:VIDEO_FMT                    - manual video, auto mount\n"
        "  FILE:VIDEO_FMT:AUDIO_FMT          - manual video+audio, auto mount\n"
        "  FILE:/MOUNT:VIDEO_FMT             - manual video, explicit mount\n"
        "  FILE:/MOUNT:VIDEO_FMT:AUDIO_FMT   - manual video+audio, explicit mount\n\n"
        "Supported formats:\n"
        "  Video: h264, h265, mjpeg\n"
        "  Audio: opus, aac\n\n"
        "Examples:\n"
        "  Auto detect, auto mount:\n"
        "    test_vod_rtsp --add /path/to/v1.mp4 --add /path/to/v2.mp4\n\n"
        "  Auto detect, explicit mount:\n"
        "    test_vod_rtsp --add /path/to/video.mp4:/stream\n\n"
        "  Manual format, auto mount:\n"
        "    test_vod_rtsp --add /path/to/v1.mp4:h264 --add /path/to/v2.mp4:h265:aac\n\n"
        "  Manual format, explicit mount:\n"
        "    test_vod_rtsp --add /path/to/video.mp4:/stream:h264:aac\n\n"
        "  Mixed:\n"
        "    test_vod_rtsp --add /path/to/v1.mp4:/s1 --add /path/to/v2.mp4:h265:opus\n");
    g_option_context_add_main_entries(optctx, entries, NULL);
    g_option_context_add_group(optctx, gst_init_get_option_group());
    if (!g_option_context_parse(optctx, &argc, &argv, &error)) {
        g_printerr("Error parsing options: %s\n", error->message);
        g_option_context_free(optctx);
        g_clear_error(&error);
        return -1;
    }
    g_option_context_free(optctx);

    // Count files from --add
    if (add_files) {
        for (int i = 0; add_files[i] != NULL; i++) {
            add_file_count++;
        }
    }

    // Check that at least one file is provided (unless interactive mode)
    if (add_file_count == 0 && !interactive_mode) {
        g_printerr("Error: At least one file must be provided via --add, or use -i for interactive mode\n");
        g_printerr("Usage: %s --add <FILE[:/MOUNT][:VIDEO_FMT][:AUDIO_FMT]> [--add ...]... [-p PORT] [-i]\n", argv[0]);
        g_printerr("\nExamples:\n");
        g_printerr("  %s --add /path/to/video.mp4:/stream\n", argv[0]);
        g_printerr("  %s --add /path/to/video.mp4:h264 -i\n", argv[0]);
        return -1;
    }

    // Register signal handlers for graceful shutdown
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Set parameters for RTSP server
    params.rtsp_port = port;
    params.param_argc = argc;
    params.param_argv = argv;

    // Create RTSP server
    pipeline_ctx = create_gst_pipeline_vod_rtsp(&params);
    if (!pipeline_ctx) {
        g_printerr("Failed to create RTSP server\n");
        return -1;
    }

    // Add all files from command line
    if (add_files) {
        for (int i = 0; add_files[i] != NULL; i++) {
            parsed_file_config_t parsed = {0};

            if (parse_file_config(add_files[i], i, &parsed) != 0) {
                g_printerr("Failed to parse --add argument: %s\n", add_files[i]);
                destroy_gst_pipeline_vod_rtsp(pipeline_ctx);
                return -1;
            }

            vod_rtsp_file_config_t file_config = {0};
            file_config.file_path = parsed.file_path;
            file_config.mount_point = parsed.mount_point;

            if (parsed.video_format) {
                file_config.auto_detect_format = 1;
                file_config.video_format = parsed.video_format;
                file_config.audio_format = parsed.audio_format;
            } else {
                file_config.auto_detect_format = 0;
            }

            ret = add_file_to_vod_rtsp(pipeline_ctx, &file_config);

            if (ret != 0) {
                g_printerr("Failed to add file: %s\n", add_files[i]);
                free_file_config(&parsed);
                destroy_gst_pipeline_vod_rtsp(pipeline_ctx);
                return -1;
            }

            auto_mount_index++;
            free_file_config(&parsed);
        }
    }

    // Print status information
    g_print("\n=== VOD RTSP Streaming Server ===\n");
    g_print("RTSP server running on port: %s\n", port);
    print_streams();

    if (interactive_mode) {
        g_print("Interactive mode: type 'help' for commands\n");
    }
    g_print("Press Ctrl+C to stop\n\n");

    // Setup stdin for interactive mode
    if (interactive_mode) {
        GIOChannel *stdin_channel = g_io_channel_unix_new(fileno(stdin));
        g_io_add_watch(stdin_channel, G_IO_IN, stdin_callback, NULL);
        g_io_channel_unref(stdin_channel);
        g_print("> ");
        fflush(stdout);
    }

    // Run RTSP server
    ret = run_gst_pipeline_vod_rtsp(pipeline_ctx);

    if (ret != 0) {
        g_printerr("Failed to run RTSP server\n");
        destroy_gst_pipeline_vod_rtsp(pipeline_ctx);
        pipeline_ctx = NULL;
        return -1;
    }

    // Cleanup
    destroy_gst_pipeline_vod_rtsp(pipeline_ctx);
    pipeline_ctx = NULL;

    // Free add_files array
    if (add_files) {
        g_strfreev(add_files);
    }

    return 0;
}
