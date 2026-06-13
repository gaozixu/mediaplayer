#include "lvmediaplayer.h"
using namespace LVGLMediaPlayer;

LVMediaPlayer::LVMediaPlayer() {
    gst_init(nullptr, nullptr);
    frame_queue = g_async_queue_new();
    player = setup_playbin();

    // 创建黑色图像描述符（适配屏幕分辨率 480x854）
    black_buffer = std::make_unique<uint8_t[]>(480 * 854 * 4);
    std::fill(black_buffer.get(), black_buffer.get() + 480 * 854 * 4, 0);

    black_img_dsc.header.w = 480;
    black_img_dsc.header.h = 854;
    black_img_dsc.header.always_zero = 0;
    black_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    black_img_dsc.data_size = 480 * 854 * 4;
    black_img_dsc.data = black_buffer.get();
    
    // 初始化双缓冲的 vector（预分配足够大的空间）
    m_pending_frame.reserve(1920 * 1080 * 4);
    m_draw_frame.reserve(1920 * 1080 * 4);
    
    // 初始化绘制图像描述符
    m_draw_img_dsc.header.w = 480;
    m_draw_img_dsc.header.h = 854;
    m_draw_img_dsc.header.always_zero = 0;
    m_draw_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    m_draw_img_dsc.data_size = 480 * 854 * 4;
    m_draw_img_dsc.data = m_draw_frame.data();
}

LVMediaPlayer::~LVMediaPlayer() {
    // 先停止渲染线程
    m_running = false;
    if (frame_queue) {
        g_async_queue_push(frame_queue, (gpointer)TERMINATE_SIGNAL);
    }
    pthread_join(render_thread, NULL);

    if (player->singal_gobj)
        g_object_unref(player->singal_gobj);
    cleanup_player();
    
    // 释放 frame_queue
    if (frame_queue) {
        g_async_queue_unref(frame_queue);
        frame_queue = nullptr;
    }
    
    if (m_timer) {
        delete m_timer;
        m_timer = nullptr;
    }
    if (m_label) {
        lv_obj_del_async(m_label);
        m_label = nullptr;
    }
    
    // 对应构造函数中的 gst_init()
    gst_deinit();
}

void LVMediaPlayer::setSource(std::string filepath) {
    m_source = filepath;

    std::cout << "Media file set to: " << m_source << std::endl;

    if (m_source.empty()) {
        std::cout << "please use setMediaFile to give a file" << std::endl;
        return;
    }

    if (m_videoOutput == nullptr) {
        std::cout << "m_videoOutput is NULL" << std::endl;
        return;
    }

    bool is_same_source = (!m_oldSource.empty() && m_source == m_oldSource);

    if (!is_same_source) {
        gst_element_set_state(player->playbin, GST_STATE_NULL);
        gst_element_get_state(player->playbin, NULL, NULL, GST_CLOCK_TIME_NONE);
        //   使用ffmpeg获取，效率更快，gst获取有点问题
        get_video_resolution_with_ffmpeg(m_source.c_str(), m_mediaWidth, m_mediaHeight);
        std::cout << "mediastream size:" << m_mediaWidth << "x" << m_mediaHeight << std::endl;
        m_oldSource = m_source;
    } else {
        std::cout << "同一个视频，重新播放\n";
        // EOS 后需要完全重置 pipeline，从头开始播放
        gst_element_set_state(player->playbin, GST_STATE_NULL);
        gst_element_get_state(player->playbin, NULL, NULL, GST_CLOCK_TIME_NONE);
    }

    // 设置播放文件路径
    char uri[512];
    snprintf(uri, sizeof(uri), "file://%s", filepath.c_str());
    g_object_set(player->playbin, "uri", uri, NULL);
    
    // 如果是同一个视频重新播放（EOS后循环），需要显式 seek 到开头
    if (is_same_source) {
        // 先设置到 PAUSED，等待 pipeline 准备好
        gst_element_set_state(player->playbin, GST_STATE_PAUSED);
        gst_element_get_state(player->playbin, NULL, NULL, GST_CLOCK_TIME_NONE);
        // seek 到开头
        gst_element_seek_simple(player->playbin, GST_FORMAT_TIME,
                               (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT), 0);
    }

    // 使用 FFmpeg 检测的实际视频分辨率来计算缩放因子
    if (m_oldMediaWidth != m_mediaWidth || m_oldMediaHeight != m_mediaHeight) {
        m_oldMediaWidth = m_mediaWidth;
        m_oldMediaHeight = m_mediaHeight;
        lv_img_set_src(m_videoOutput->m_img, &black_img_dsc);

        // 防止除零错误，计算缩放因子使视频适配屏幕
        if (m_mediaWidth > 0 && m_mediaHeight > 0) {
            double videoOutputWidth = m_videoOutput->m_width;
            double videoOutputHeight = m_videoOutput->m_height;
            // 计算宽高比，选择较小的缩放因子以保持比例
            double scale_w = videoOutputWidth / m_mediaWidth;
            double scale_h = videoOutputHeight / m_mediaHeight;
            double scale = (scale_w < scale_h) ? scale_w : scale_h;
            m_scaleFator = scale * 256;
            lv_img_set_zoom(m_videoOutput->m_img, m_scaleFator);
            std::cout << "scaleFator:" << m_scaleFator << std::endl;
        } else {
            std::cerr << "Warning: Invalid video resolution, cannot calculate scale factor" << std::endl;
        }
    }
}
CustomPlayBin *LVGLMediaPlayer::LVMediaPlayer::setup_playbin() {
    if (this->player)
        return this->player;
    CustomPlayBin *player = g_new0(CustomPlayBin, 1);
    if (!player)
        return nullptr;

    // 创建 playbin
    player->playbin = gst_element_factory_make("playbin", "playbin");
    if (!player->playbin) {
        g_printerr("Failed to create playbin\n");
        g_free(player);
        return NULL;
    }

    // 1. 创建 appsink（视频输出）
    player->appsink = gst_element_factory_make("appsink", "video-sink");
    if (!player->appsink) {
        g_printerr("Failed to create appsink\n");
        gst_object_unref(player->playbin);
        g_free(player);
        return NULL;
    }

    // 配置 appsink
    // drop=FALSE: 不丢弃任何帧，确保完整播放
    // 使用大缓冲区（60）避免渲染线程与LVGL主线程的竞争
    g_object_set(player->appsink,
                 "emit-signals", TRUE,
                 "sync", TRUE,
                 "drop", FALSE,
                 "qos", FALSE,
                 "max-buffers", 60,
                 NULL);
    g_signal_connect(player->appsink, "new-sample",
                     G_CALLBACK(on_new_sample), this);

    // 2. 创建 capsfilter 强制 BGRA 格式
    // 不指定宽高，让 videoscale 自动缩放，避免强制分辨率导致 pipeline 出错
    GstElement *capsfilter = gst_element_factory_make("capsfilter", "capsfilter");
    if (!capsfilter) {
        g_printerr("Failed to create capsfilter\n");
        gst_object_unref(player->playbin);
        gst_object_unref(player->appsink);
        g_free(player);
        return NULL;
    }

    GstCaps *caps = gst_caps_new_simple(
        "video/x-raw",
        "format", G_TYPE_STRING, "BGRA",
        NULL);
    g_object_set(capsfilter, "caps", caps, NULL);
    gst_caps_unref(caps);

    // 3. 创建 videoconvert 和 videoscale（可选）
    GstElement *videoconvert = gst_element_factory_make("videoconvert", "videoconvert");
    GstElement *videoscale = gst_element_factory_make("videoscale", "videoscale");
    if (!videoconvert || !videoscale) {
        g_printerr("Failed to create videoconvert or videoscale\n");
        gst_object_unref(player->playbin);
        gst_object_unref(player->appsink);
        if (capsfilter) gst_object_unref(capsfilter);
        if (videoconvert) gst_object_unref(videoconvert);
        if (videoscale) gst_object_unref(videoscale);
        g_free(player);
        return NULL;
    }

    // 设置 videoscale 的缩放方法（nearest-neighbour）
    // g_object_set(videoscale, "method", GST_VIDEO_CHROMA_MODE_NONE, NULL);

    // 4. 创建 bin 封装 videoconvert + videoscale + capsfilter
    GstElement *video_bin = gst_bin_new("video-bin");
    gst_bin_add_many(GST_BIN(video_bin), videoconvert, videoscale, capsfilter, player->appsink, NULL);
    gst_element_link_many(videoconvert, videoscale, capsfilter, player->appsink, NULL);

    // 添加 ghost pad 到 bin
    GstPad *pad = gst_element_get_static_pad(videoconvert, "sink");
    gst_element_add_pad(video_bin, gst_ghost_pad_new("sink", pad));
    gst_object_unref(pad);

    // 5. 设置 playbin 的视频输出为自定义 bin
    g_object_set(player->playbin, "video-sink", video_bin, NULL);

    // 6. 设置音频输出（默认 autoaudiosink）
    GstElement *audiosink = gst_element_factory_make("autoaudiosink", "audio-sink");
    if (!audiosink) {
        g_printerr("Failed to create autoaudiosink\n");
        gst_object_unref(player->playbin);
        gst_object_unref(video_bin);
        g_free(player);
        return NULL;
    }
    g_object_set(player->playbin, "audio-sink", audiosink, NULL);

    GstBus *bus = gst_element_get_bus(player->playbin);
    gst_bus_add_watch(bus, busCallback, this);
    gst_object_unref(bus); // 可以安全释放，因为 gst_bus_add_watch 已经持有引用

    // 创建主循环
    player->m_loop = g_main_loop_new(NULL, FALSE);
    // 在子线程中运行 GMainLoop
    player->m_thread = g_thread_new("main_loop_thread", run_main_loop, player->m_loop);

    pthread_create(&render_thread, NULL, render_thread_func, this);

    // c类型
    // player->singal_gobj = g_object_new(G_TYPE_OBJECT, NULL);
    player->singal_gobj = static_cast<GObject *>(g_object_new(G_TYPE_OBJECT, NULL));
    GType player_type = G_TYPE_FROM_INSTANCE(player->singal_gobj);
    player_signals[SIGNAL_EOS] = g_signal_new(
        "eos-reached",                 // 信号名
        player_type,                   // 类型
        G_SIGNAL_RUN_LAST,             // 信号触发时机
        0,                             // 信号默认处理函数偏移量
        NULL, NULL,                    // 默认 accumulator 和 marshaller
        g_cclosure_marshal_VOID__VOID, // 信号参数类型（无参数）
        G_TYPE_NONE, 0                 // 返回值类型（无）
    );
    // 连接信号到槽
    g_signal_connect(player->singal_gobj, "eos-reached", G_CALLBACK(on_eos_callback), this);
    // 1. 强制释放所有内存
    decltype(img_buffer_data){}.swap(img_buffer_data);
    decltype(img_buffers){}.swap(img_buffers);

    // 2. 预分配新内存
    try {
        img_buffer_data.reserve(m_buffer_size);
        img_buffers.reserve(m_buffer_size);

        // 3. 延迟初始化（使用时再emplace_back）
    } catch (...) {
        // 处理内存不足异常
        throw std::runtime_error("Failed to allocate video buffers");
    }

    for (size_t i = 0; i < m_buffer_size; ++i) {
        // 3.1 分配图像数据缓冲区（vector 自动管理内存）
        // 缓冲区必须按最大视频分辨率分配，因为 GStreamer 解码输出的是原始视频帧
        // 屏幕分辨率是 480x854，但视频帧可能是 1080p 等更高分辨率
        img_buffer_data.emplace_back(1920 * 1080 * 4);
        lv_img_dsc_t desc;
        // 使用屏幕分辨率初始化，实际视频分辨率在 render_thread_func 中更新
        desc.header.w = 480;
        desc.header.h = 854;
        desc.header.always_zero = 0;
        desc.header.cf = LV_IMG_CF_TRUE_COLOR;
        desc.data_size = 1920 * 1080 * 4;
        desc.data = img_buffer_data.back().data();

        img_buffers.push_back(desc);
    }
    printf("初始化成功\n");
    return player;
}

void LVMediaPlayer::setVideoOutput(LVVideoOutput *videoOutput) {
    m_videoOutput = videoOutput;
}

void LVGLMediaPlayer::LVMediaPlayer::setFrameRateLabel(lv_obj_t *label) {
    if (m_label) {
        lv_obj_del_async(m_label);
        m_label = nullptr;
    }
    m_label = label;
    if (m_label && m_timer == nullptr) {
        m_timer = new LVGLTimer::LVTimer(
            [this]() { // 直接捕获 this，访问 LVMediaPlayer 成员
                if (m_label) {
                    char buf[32];
                    // 使用 exchange 原子操作获取并清零，避免丢失帧计数
                    int fps = m_framerate.exchange(0);
                    snprintf(buf, sizeof(buf), "%d", fps);
                    lv_label_set_text(m_label, buf);
                }
            },
            1000);
    }
}

std::string LVGLMediaPlayer::LVMediaPlayer::source() {
    return m_source;
}

void LVGLMediaPlayer::LVMediaPlayer::cleanup_player() {
    if (!player) return;
    
    gst_element_set_state(player->playbin, GST_STATE_NULL);
    if (player->m_loop) {
        g_main_loop_quit(player->m_loop);
        g_thread_join(player->m_thread);
        g_main_loop_unref(player->m_loop);
        player->m_loop = NULL;
    }
    if (player->playbin) {
        GstElement *appsink = gst_bin_get_by_name(GST_BIN(player->playbin), "video-sink");
        if (appsink) {
            g_signal_handlers_disconnect_by_data(appsink, this);
            gst_object_unref(appsink);
        }
        GstBus *bus = gst_element_get_bus(player->playbin);
        gst_bus_remove_watch(bus);
        gst_object_unref(bus);
        gst_object_unref(player->playbin);
    }
    g_free(player);
    player = nullptr;  // 避免悬空指针
}

double LVGLMediaPlayer::LVMediaPlayer::scaleFator() {
    return m_scaleFator;
}

void LVGLMediaPlayer::LVMediaPlayer::play() {
    if (!player) {
        printf("播放器初始化失败！\n");
        return;
    }
    GstState current_state, pending_state;
    GstStateChangeReturn ret;

    // 获取当前状态
    ret = gst_element_get_state(player->playbin, &current_state, &pending_state, GST_CLOCK_TIME_NONE);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        g_printerr("Failed to query current state!\n");
        return;
    }

    // 如果不在播放状态，则启动播放
    if (current_state != GST_STATE_PLAYING) {
        GstStateChangeReturn change_ret = gst_element_set_state(player->playbin, GST_STATE_PLAYING);
        if (change_ret == GST_STATE_CHANGE_FAILURE) {
            g_printerr("Failed to start playback!\n");
        } else {
            g_print("Playback started.\n");
        }
    } else {
        g_print("Already playing.\n");
    }
}

GstFlowReturn LVMediaPlayer::on_new_sample(GstAppSink *appsink, gpointer data) {
    LVMediaPlayer *instance = static_cast<LVMediaPlayer *>(data);
    GstSample *sample = gst_app_sink_pull_sample(appsink);
    if (!sample)
        return GST_FLOW_ERROR;
    GstBuffer *buffer = gst_sample_get_buffer(sample);

    g_async_queue_push(instance->frame_queue, gst_buffer_ref(buffer));
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

void *LVGLMediaPlayer::LVMediaPlayer::render_thread_func(gpointer data) {
    LVMediaPlayer *instance = static_cast<LVMediaPlayer *>(data);
    instance->m_running = true;

    while (instance->m_running) {
        gpointer data = g_async_queue_pop(instance->frame_queue);

        // 检查终止信号
        if (data == (gpointer)instance->TERMINATE_SIGNAL) {
            g_print("Received terminate signal\n");
            break;
        }

        // 检查数据有效性
        if (!data) {
            continue;
        }

        GstBuffer *buffer = static_cast<GstBuffer *>(data);
        GstMapInfo map;

        if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
            // 使用 FFmpeg 检测的实际视频分辨率
            uint32_t frame_w = static_cast<uint32_t>(instance->m_mediaWidth);
            uint32_t frame_h = static_cast<uint32_t>(instance->m_mediaHeight);

            // 分辨率未设置时跳过，等待 setSource 完成后再渲染
            if (frame_w == 0 || frame_h == 0) {
                gst_buffer_unmap(buffer, &map);
                gst_buffer_unref(buffer);
                continue;
            }

            size_t required_size = frame_w * frame_h * 4;

            // 双缓冲：写入 pending_frame
            {
                std::lock_guard<std::mutex> lock(instance->m_frame_mutex);
                
                // 确保 pending_frame 足够大
                if (instance->m_pending_frame.size() != required_size) {
                    instance->m_pending_frame.resize(required_size);
                }

                // 复制帧数据到 pending_frame
                size_t copy_size = (map.size < required_size) ? map.size : required_size;
                memcpy(instance->m_pending_frame.data(), map.data, copy_size);
                
                // 更新图像描述符
                instance->m_draw_img_dsc.header.w = frame_w;
                instance->m_draw_img_dsc.header.h = frame_h;
                instance->m_draw_img_dsc.data_size = required_size;
                instance->m_draw_img_dsc.data = instance->m_draw_frame.data();
                
                // 标记有新帧
                instance->m_new_frame_ready = true;
            }

            // 检查 m_videoOutput 是否有效
            if (instance->m_videoOutput && instance->m_videoOutput->m_img) {
                // 使用 LVGL 异步调用确保在主线程执行 UI 操作
                auto *params = new RenderParams{&instance->m_draw_img_dsc, instance->m_videoOutput->m_img, instance};
                lv_async_call([](void *user_data) {
                    auto *p = static_cast<RenderParams *>(user_data);
                    if (p && p->instance) {
                        LVGLMediaPlayer::LVMediaPlayer *inst = static_cast<LVGLMediaPlayer::LVMediaPlayer *>(p->instance);
                        
                        std::lock_guard<std::mutex> lock(inst->m_frame_mutex);
                        if (inst->m_new_frame_ready) {
                            // 交换缓冲区
                            inst->m_draw_frame = std::move(inst->m_pending_frame);
                            inst->m_pending_frame.clear();
                            
                            // 更新图像描述符的数据指针
                            inst->m_draw_img_dsc.data = inst->m_draw_frame.data();
                            
                            // 更新显示
                            lv_img_cache_invalidate_src(p->img_desc);
                            lv_img_set_src(p->video_img, p->img_desc);
                            
                            inst->m_new_frame_ready = false;
                            inst->m_framerate++;
                        }
                        delete p;
                    }
                }, params);
            }

            gst_buffer_unmap(buffer, &map);
        }
        gst_buffer_unref(buffer);
    }

    return nullptr;
}

void LVGLMediaPlayer::LVMediaPlayer::on_eos_callback(GObject *gobj, gpointer user_data) {
    printf("Slot: Playback finished! Restarting...\n");

    LVMediaPlayer *instance = static_cast<LVMediaPlayer *>(user_data);
    if (!instance)
        return;

    // 只播放一个视频，循环播放
    const char *next_source = "/userdata/A.avi";

    // 使用 lv_async_call 将操作延迟到主线程执行，避免线程安全问题
    // 因为 setSource 中会调用 LVGL API，而 LVGL 不是线程安全的
    char *source_copy = strdup(next_source);
    auto *params = new EOSCallbackParams{instance, source_copy};
    lv_async_call([](void *user_data) {
        auto *p = static_cast<EOSCallbackParams *>(user_data);
        if (p && p->instance && p->source) {
            auto *player = static_cast<LVMediaPlayer *>(p->instance);
            player->setSource(p->source);
            player->play();
            free(p->source);
            delete p;
        }
    }, params);
    
    return;
}

bool LVGLMediaPlayer::LVMediaPlayer::get_video_resolution_with_ffmpeg(const char *filepath, std::atomic<int> &width, std::atomic<int> &height) {
    // av_register_all(); // 不再需要！在 FFmpeg 4.0+ 中，avformat_open_input() 会自动初始化所需的组件，因此可以 直接删除 av_register_all

    AVFormatContext *fmt_ctx = nullptr;
    if (avformat_open_input(&fmt_ctx, filepath, nullptr, nullptr) != 0) {
        fprintf(stderr, "Could not open file %s\n", filepath);
        return false;
    }

    if (avformat_find_stream_info(fmt_ctx, nullptr) < 0) {
        fprintf(stderr, "Could not find stream information\n");
        avformat_close_input(&fmt_ctx);
        return false;
    }

    // 查找第一个视频流
    int video_stream_idx = -1;
    for (unsigned int i = 0; i < fmt_ctx->nb_streams; i++) {
        if (fmt_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            video_stream_idx = i;
            break;
        }
    }

    if (video_stream_idx == -1) {
        fprintf(stderr, "Could not find video stream\n");
        avformat_close_input(&fmt_ctx);
        return false;
    }

    // 获取分辨率
    AVCodecParameters *codec_params = fmt_ctx->streams[video_stream_idx]->codecpar;
    width = codec_params->width;
    height = codec_params->height;

    avformat_close_input(&fmt_ctx);
    return true;
}
gboolean LVMediaPlayer::LVMediaPlayer::busCallback(GstBus *bus, GstMessage *msg, gpointer data) {
    LVMediaPlayer *instance = static_cast<LVMediaPlayer *>(data);
    if (!instance || !instance->player)
        return TRUE;

    switch (GST_MESSAGE_TYPE(msg)) {
        case GST_MESSAGE_EOS: {
            // 发送信号
            g_signal_emit(instance->player->singal_gobj, instance->player_signals[SIGNAL_EOS], 0);
            static int jj = 0;
            jj++;
            printf("已经播放%d次\n", jj);
            break;
        }
        case GST_MESSAGE_ERROR: {
            GError *err = nullptr;
            gchar *debug_info = nullptr;
            gst_message_parse_error(msg, &err, &debug_info);
            g_printerr("Error: %s\n", err->message);
            g_error_free(err);
            g_free(debug_info);

            // 发生错误时停止播放
            gst_element_set_state(instance->player->playbin, GST_STATE_NULL);
            break;
        }
        default:
            break;
    }
    return TRUE;
}
// 子线程函数：运行 GMainLoop
gpointer LVMediaPlayer::LVMediaPlayer::run_main_loop(gpointer data) {
    GMainLoop *loop = (GMainLoop *)data;
    g_main_loop_run(loop);
    return NULL;
}