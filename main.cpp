/*
 * Copyright (c) 2021 Rockchip, Inc. All Rights Reserved.
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */
/*
 * Copyright (c) 2025 广州市星翼电子科技有限公司（正点原子）All Rights Reserved.
 *
 * @author: Deng Zhimao
 * @email: dengzhimao@alientek.com
 * B站作品: https://space.bilibili.com/474103963?spm_id_from=333.788.0.0

 * 开源电子网: http://www.openedv.com/forum.php
 * 正点原子官网: https://www.alientek.com
 * 店铺: https://zhengdianyuanzi.tmall.com
 *
 * LICENCE GPLV3
 */
extern "C" {
#include "main.h"
#include <lvgl/lv_conf.h>
#include <lvgl/lvgl.h>
}
#include "lvmediaplayer.h"

using namespace LVGLMediaPlayer;
// 字库结构体实例
lv_ft_info_t ft_info;

// 开发板中字体库路径
#define FREETYPE_FONT_FILE ("/usr/share/fonts/AlibabaPuHuiTi-2-105-Heavy.otf")

static std::atomic<int> quit{0};
static void sigterm_handler(int sig) {
    fprintf(stderr, "signal %d\n", sig);
    quit = 1;
}

int main(int argc, char **argv) {
    signal(SIGINT, sigterm_handler);

    // 以最高主频跑
    system("echo performance > /sys/devices/system/cpu/cpufreq/policy0/scaling_governor");
    // 一切LVGL应用的开始，必须加上这个初始化
    lv_port_init();

    ft_info.name = FREETYPE_FONT_FILE; // 使用绝对路径指定字体文件
    ft_info.weight = 48;               // 字体大小（适配 3 寸 480x854 屏幕）
    ft_info.style = FT_FONT_STYLE_NORMAL;
    ft_info.mem = NULL;

    // 初始化字体
    if (!lv_ft_font_init(&ft_info)) {
        printf("create failed.");
        return -1;
    }

    // lv_log_register_print_cb(nullptr); // 禁用所有日志输出 不起作用　

    // 创建一个屏幕对象
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0); // 设置背景色为黑色
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);       // 确保背景完全不透明
    /*****************************用户程序开始*************************************/
    LVMediaPlayer *player = new LVMediaPlayer;
    LVVideoOutput *m_videoOutput = new LVVideoOutput(scr);
    // 屏幕分辨率：480(H) x 854(V)，视频输出适配屏幕尺寸
    m_videoOutput->setSize(480, 854);
    m_videoOutput->setAlign(LV_ALIGN_CENTER);
    player->setVideoOutput(m_videoOutput);

    player->setSource("/userdata/A.avi");
    player->play();
    lv_obj_t *m_label = lv_label_create(lv_scr_act());
    player->setFrameRateLabel(m_label);
    lv_label_set_text(m_label, "0");
    lv_obj_align(m_label, LV_ALIGN_TOP_RIGHT, -50, 10);  // 适配 3 寸小屏幕
    lv_obj_set_style_text_font(m_label, ft_info.font, 0);
    lv_obj_set_style_text_color(m_label, lv_color_hex(0xFFFFFF), 0);

    // lv_obj_set_pos(m_label, 1000, 30);
    // lv_obj_set_style_text_font(label, &lv_font_montserrat_48, 0);
    // lv_obj_set_style_text_color(m_label, lv_palette_main(LV_PALETTE_RED), 0);
    // lv_obj_set_style_bg_color(m_label, LV_COLOR_MAKE(255, 255, 255), 0); // RGB 白色
    /******************************结束******************************************/
    while (!quit) {
        /* 调用LVGL任务处理函数，LVGL所有的事件、绘制、送显等都在该接口内完成 */
        lv_task_handler();
        usleep(100);
    }

    // 清理资源
    delete player;
    delete m_videoOutput;

    return 0;
}
