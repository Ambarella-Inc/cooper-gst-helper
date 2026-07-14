/*******************************************************************************
 * amba_gst_helper_if.h
 *
 * History:
 *  2023/11/21 - [Zhi He] create file
 *
 * Copyright 2023 Ambarella International LP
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
 ******************************************************************************/

#ifndef __AMBA_GST_HELPER_IF_H__
#define __AMBA_GST_HELPER_IF_H__

#ifdef __cplusplus
extern "C" {
#endif

//lib version
#define AMBA_GST_HELPER_LIB_MAJOR 0
#define AMBA_GST_HELPER_LIB_MINOR 0
#define AMBA_GST_HELPER_LIB_PATCH 8

// do not eidt below struct, it must sync with dect_obj_t
// in nnstreamer/tensor_decoder/tensordec-boundingbox-ori.c

////////////////////// start  //////////////////////////

#define DMAX_OUT_BBOX_NUM 200

typedef struct
{
    int valid;
    int class_id;
    float x;
    float y;
    float width;
    float height;
    float prob;
} det_bbox_t;

typedef struct nn_result_s {
  int valid_det_count;
  det_bbox_t detections[DMAX_OUT_BBOX_NUM];
} nn_result_t;

//////////////////////  end  //////////////////////////

typedef int (* f_app_sink_callback_t) (void * p_ctx,
    det_bbox_t * p_det_box,
    unsigned int num_det_box,
    unsigned char * p_seg,
    unsigned int seg_width,
    unsigned int seg_height);

//cam_inferecne

typedef struct {
    int use_nnstreamer; // 0 use mlinference, 1 use tensor_filter
    int use_video_scale_convert_elements; // this is optional for amba ml inference approach

    // scaled width, height
    int scaled_width, scaled_height;

    // model path
    const char * nn_model_path;

    // label file path
    const char * nn_model_label_path;

    // tensor filter custom,
    // eg "in_name:images,out_name:1037+1017+997,in_data_fmt:0.0.8.0" for yolov5
    const char * tensor_filter_custom_value;

    // tensor decoder mode
    // postp sub plugin name, "bounding_boxes_ori", output bbox info (det_bbox_t)
    const char * tensor_decoder_mode_value;

    // tensor decode options
    const char * tensor_decoder_option1_value; // postp type, "amba_yolov5"
    const char * tensor_decoder_option4_value; // output resolution, eg "1280:720"
    const char * tensor_decoder_option5_value; // input resolution, eg "416:416"

    const char * cam_element_name;
    //const char * inference_element_name; // always "mlinference" or "tensor_filter"

    f_app_sink_callback_t f_app_sink_callback;
    void * p_app_sink_callback_ctx;

    int param_argc;
    char ** param_argv;

    int cam_src_id;
} pipeline_cam_inference_params_t;

void * create_gst_pipeline_cam_inference(
    pipeline_cam_inference_params_t * p_param);

int run_gst_pipeline_cam_inference(
    void * p_ctx);

int quit_gst_pipeline_cam_inference(
    void * p_ctx);

void destroy_gst_pipeline_cam_inference(
    void * p_ctx);

//demux_dec_inference

typedef struct {
    int use_nnstreamer; // 0 use mlinference, 1 use tensor_filter
    int use_video_scale_convert_elements; // this is optional for amba ml inference approach

    // scaled width, height
    int scaled_width, scaled_height;

    // model path
    const char * nn_model_path;

    // label file path
    const char * nn_model_label_path;

    // tensor filter custom
    const char * tensor_filter_custom_value;

    // tensor decoder mode
    // postp sub plugin name, "bounding_boxes_ori", output bbox info (det_bbox_t)
    const char * tensor_decoder_mode_value;

    // tensor decode options
    const char * tensor_decoder_option1_value; // postp type, "amba_yolov5"
    const char * tensor_decoder_option4_value; // output resolution, eg "1280:720"
    const char * tensor_decoder_option5_value; // input resolution, eg "416:416"

    //const char * file_input_element_name; // always "file_input"
    const char * demuxer_element_name;
    const char * codec_parser_element_name;
    const char * decoder_element_name;
    //const char * video_convert_element_name; // always "videoconvert"
    //const char * inference_element_name; // always "mlinference" or "tensor_filter"

    f_app_sink_callback_t f_app_sink_callback;
    void * p_app_sink_callback_ctx;

    int param_argc;
    char ** param_argv;

    const char * media_file_name;
} pipeline_demux_dec_inference_params_t;

void * create_gst_pipeline_demux_dec_inference(
    pipeline_demux_dec_inference_params_t * p_param);

int run_gst_pipeline_demux_dec_inference(
    void * p_ctx);

int quit_gst_pipeline_demux_dec_inference(
    void * p_ctx);

void destroy_gst_pipeline_demux_dec_inference(
    void * p_ctx);

//venccap_rtsp_loop_record

typedef struct {
    // RTSP configuration
    const char * rtsp_port;              // RTSP port (e.g., "8554")
    const char * rtsp_mount_point;       // RTSP mount point (e.g., "/test")

    // Recording configuration
    const char * output_file_path;        // Output file path and name template (e.g., "output", will generate output_00000000.mp4)
    int max_files;                        // Maximum number of files limit (e.g., 5)
    unsigned long long max_size_time;     // Maximum duration limit in nanoseconds (e.g., 5000000000 for 5 seconds)

    // Video source configuration
    int video_stream_id;                 // Video stream ID (e.g., 0)
    const char * video_enc_settings;     // Video encoding settings string (optional, NULL for default)
    const char * video_format;           // Video format (e.g., "h264", "h265", "mjpeg", default "h264")

    // Audio source configuration
    const char * audio_source_element;   // Audio source element name (e.g., "alsasrc", default "alsasrc")
    const char * audio_source_settings;  // Audio source settings string (optional, NULL for default)

    // Audio encoding configuration
    const char * audio_encoder;          // Audio encoder name (e.g., "opusenc")
    const char * audio_encoder_settings; // Audio encoder settings string (optional, NULL for default)
    const char * audio_format;           // Audio format (e.g., "opus", "aac", default inferred from encoder)

    // Interpipe configuration (optional, has default values)
    const char * interpipe_video_name;   // Video interpipe name (default "video_pipe")
    const char * interpipe_audio_name;   // Audio interpipe name (default "audio_pipe")

    // GStreamer initialization parameters
    int param_argc;
    char ** param_argv;
} pipeline_venccap_rtsp_loop_record_params_t;

void * create_gst_pipeline_venccap_rtsp_loop_record(
    pipeline_venccap_rtsp_loop_record_params_t * p_param);

int run_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx);

int quit_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx);

void destroy_gst_pipeline_venccap_rtsp_loop_record(
    void * p_ctx);

//uri_dec_inference - supports RTSP stream and local file

typedef struct {
    int use_nnstreamer;                   // 0: use mlinference, 1: use tensor_filter

    // video convert element name (e.g., "videoconvert", "videoconvertscale")
    // NULL or empty string to disable video convert
    // output format is always NV12
    const char * video_convert_element_name;

    // scaled width, height (0 to disable videoscale)
    int scaled_width, scaled_height;

    // model path
    const char * nn_model_path;

    // label file path
    const char * nn_model_label_path;

    // tensor filter custom,
    // eg "in_name:images,out_name:1037+1017+997,in_data_fmt:0.0.8.0" for yolov5
    const char * tensor_filter_custom_value;

    // tensor decoder mode
    // postp sub plugin name, "bounding_boxes_ori", output bbox info (det_bbox_t)
    const char * tensor_decoder_mode_value;

    // tensor decode options
    const char * tensor_decoder_option1_value; // postp type, "amba_yolov5"
    const char * tensor_decoder_option4_value; // output resolution, eg "1280:720"
    const char * tensor_decoder_option5_value; // input resolution, eg "416:416"

    // URI input (supports rtsp://, file://, http://, etc.)
    const char * uri;

    // uridecodebin properties settings (gst-launch style string)
    // eg: "buffer-size=4096 buffer-duration=5000000000"
    const char * uridecodebin_settings;

    // source element properties settings (gst-launch style string)
    // used to configure rtspsrc/souphttpsrc/filesrc etc.
    // eg: "latency=100 protocols=tcp buffer-mode=0"
    const char * source_settings;

    f_app_sink_callback_t f_app_sink_callback;
    void * p_app_sink_callback_ctx;

    // GStreamer initialization parameters
    int param_argc;
    char ** param_argv;
} pipeline_uri_dec_inference_params_t;

void * create_gst_pipeline_uri_dec_inference(
    pipeline_uri_dec_inference_params_t * p_param);

int run_gst_pipeline_uri_dec_inference(
    void * p_ctx);

int quit_gst_pipeline_uri_dec_inference(
    void * p_ctx);

void destroy_gst_pipeline_uri_dec_inference(
    void * p_ctx);

//vod_rtsp

// Single file configuration for dynamic mount point addition
typedef struct {
    const char * file_path;              // MP4 file path to stream
    const char * mount_point;            // RTSP mount point for this file (e.g., "/video1")

    // Format configuration
    int auto_detect_format;              // 0: auto detect format, 1: use manual format (default: 0)
    const char * video_format;           // Manual video format (e.g., "h264", "h265", "mjpeg")
                                         // Used only when auto_detect_format is 1
    const char * audio_format;           // Manual audio format (e.g., "opus", "aac")
                                         // Used only when auto_detect_format is 1
                                         // Can be NULL if no audio stream
} vod_rtsp_file_config_t;

typedef struct {
    // RTSP configuration
    const char * rtsp_port;              // RTSP port (e.g., "8554")

    // Legacy single file support (for backward compatibility)
    // If file_path is set, it will be automatically added with rtsp_mount_point
    const char * rtsp_mount_point;       // RTSP mount point (e.g., "/vod") - used with file_path for backward compatibility
    const char * file_path;              // MP4 file path to stream (optional, for backward compatibility)

    // Format configuration (used with file_path for backward compatibility)
    int auto_detect_format;              // 0: auto detect format, 1: use manual format (default: 0)
    const char * video_format;           // Manual video format (e.g., "h264", "h265", "mjpeg")
                                         // Used only when auto_detect_format is 1
    const char * audio_format;           // Manual audio format (e.g., "opus", "aac")
                                         // Used only when auto_detect_format is 1
                                         // Can be NULL if no audio stream

    // GStreamer initialization parameters
    int param_argc;
    char ** param_argv;
} pipeline_vod_rtsp_params_t;

void * create_gst_pipeline_vod_rtsp(
    pipeline_vod_rtsp_params_t * p_param);

// Add a file to RTSP server with specified mount point
// Can be called before or after run_gst_pipeline_vod_rtsp()
// Returns 0 on success, -1 on failure
int add_file_to_vod_rtsp(
    void * p_ctx,
    vod_rtsp_file_config_t * file_config);

// Remove a mount point from RTSP server
// Can be called after run_gst_pipeline_vod_rtsp()
// Returns 0 on success, -1 on failure
int remove_file_from_vod_rtsp(
    void * p_ctx,
    const char * mount_point);

// Stream info for query API
// All string fields are newly allocated copies, caller must free with free_vod_rtsp_stream_info()
typedef struct {
    char * mount_point;                  // RTSP mount point (allocated copy)
    char * file_path;                    // Original file path (allocated copy)
    char * video_format;                 // Detected/configured video format (allocated copy, may be NULL)
    char * audio_format;                 // Detected/configured audio format (allocated copy, may be NULL)
} vod_rtsp_stream_info_t;

// Get number of currently mounted streams
// Returns count of mounted streams
int get_vod_rtsp_stream_count(void * p_ctx);

// Get stream info by index
// index: 0 to (count-1)
// info: pointer to store stream info (strings are newly allocated copies)
// Caller must call free_vod_rtsp_stream_info() to free the strings
// Returns 0 on success, -1 on failure (invalid index)
int get_vod_rtsp_stream_info(
    void * p_ctx,
    int index,
    vod_rtsp_stream_info_t * info);

// Free stream info strings allocated by get_vod_rtsp_stream_info()
void free_vod_rtsp_stream_info(vod_rtsp_stream_info_t * info);

int run_gst_pipeline_vod_rtsp(
    void * p_ctx);

int quit_gst_pipeline_vod_rtsp(
    void * p_ctx);

void destroy_gst_pipeline_vod_rtsp(
    void * p_ctx);


typedef struct {
    unsigned char ver_major;
    unsigned char ver_minor;
    unsigned char ver_patch;
    unsigned char ver_reserved;

    unsigned short date_year;
    unsigned char date_month;
    unsigned char date_day;
} amba_gst_helper_version_t;

/*! @function amba_gst_helper_version_t
 *  @brief get version of ambarella gstreamer helper
 *  @param version struct of version
 */
void amba_gst_helper_get_version(amba_gst_helper_version_t * version);

#ifdef __cplusplus
}
#endif

#endif

