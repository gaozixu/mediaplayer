#include <iostream>
#include <mutex>

extern "C" {
#include <gstreamer-1.0/gst/app/gstappsink.h>
#include <gstreamer-1.0/gst/gst.h>
#include <gstreamer-1.0/gst/pbutils/pbutils.h>
#include <gstreamer-1.0/gst/video/video.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#include "main.h"
#include <lvgl/lv_conf.h>
#include <lvgl/lvgl.h>
}
#include "lvtimer.h"
#include "lvvideooutput.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#define TERMINATE_SIGNAL_ID 42
using namespace LVGLTimer;
using namespace LVGLVideoOutput;

// 渲染参数结构体，用于异步调用
struct RenderParams {
    lv_img_dsc_t *img_desc;
    lv_obj_t *video_img;
    void *instance;  // LVMediaPlayer*
};

// EOS 回调参数结构体，用于异步调用
struct EOSCallbackParams {
    void *instance;  // LVMediaPlayer*
    char *source;
};

enum {
    SIGNAL_EOS,
    N_SIGNALS
};
namespace LVGLMediaPlayer {
class CustomPlayBin {

  public:
    GstElement *playbin = nullptr;
    GstElement *appsink = nullptr;
    gint stream_width;
    gint stream_height;
    GMainLoop *m_loop = nullptr;
    GThread *m_thread = nullptr;
    GObject *singal_gobj;
};
class LVMediaPlayer {
  public:
    LVMediaPlayer();
    ~LVMediaPlayer();
    void setSource(std::string filepath);
    void setVideoOutput(LVVideoOutput *videoOutput);
    void setFrameRateLabel(lv_obj_t *label);

    const gchar *TERMINATE_SIGNAL = "TERMINATE";
    std::string source();
    GAsyncQueue *frame_queue = nullptr;
    LVVideoOutput *m_videoOutput = nullptr;
    int m_buffer_size;
    pthread_t render_thread;
    std::vector<std::vector<uint8_t>> img_buffer_data; // 存储图像数据（自动管理内存）
    std::vector<lv_img_dsc_t> img_buffers;             // 存储 LVGL 图像描述符
    std::atomic<int> m_framerate{0};
    std::atomic<bool> m_running{false};
    int m_current_buffer_idx = 0;
    int m_state;
    CustomPlayBin *player = nullptr;
    enum State {
        StoppedState,
        PlayingState,
        PausedState,
    };

    void cleanup_player();
    double scaleFator();

    void play();

  private:
    guint player_signals[N_SIGNALS];
    std::string m_source = "";
    std::string m_oldSource = "";
    std::atomic<int> m_mediaWidth{0};
    std::atomic<int> m_mediaHeight{0};
    int m_oldMediaWidth = 0;
    int m_oldMediaHeight = 0;
    double m_scaleFator = 256;
    lv_obj_t *m_label = nullptr;
    LVTimer *m_timer = nullptr;
    std::unique_ptr<uint8_t[]> black_buffer; // 会自动释放，离开作用域时（例如函数结束、对象析构或代码块结束），其析构函数会被调用
    lv_img_dsc_t black_img_dsc;              // 黑色图像描述符
    
    // 双缓冲机制：防止渲染线程和 LVGL 主线程的数据竞争
    std::mutex m_frame_mutex;
    std::vector<uint8_t> m_pending_frame;    // 渲染线程写入
    std::vector<uint8_t> m_draw_frame;       // LVGL 读取
    lv_img_dsc_t m_draw_img_dsc;             // LVGL 使用的图像描述符
    bool m_new_frame_ready = false;          // 是否有新帧待显示
    
    bool get_video_resolution_with_ffmpeg(const char *filepath, std::atomic<int> &width, std::atomic<int> &height);
    static gboolean busCallback(GstBus *bus, GstMessage *msg, gpointer data);
    static gpointer run_main_loop(gpointer data);
    CustomPlayBin *setup_playbin();
    static GstFlowReturn on_new_sample(GstAppSink *appsink, gpointer data);
    static void *render_thread_func(gpointer data);
    static void on_eos_callback(GObject *gobj, gpointer user_data);
};
} // namespace LVGLMediaPlayer