#ifndef LVGLVIDEOOUTPUT
#define LVGLVIDEOOUTPUT
#include <iostream>

extern "C" {
#include <lvgl/lv_conf.h>
#include <lvgl/lvgl.h>
}

namespace LVGLVideoOutput {
class LVVideoOutput {
  public:
    LVVideoOutput(lv_obj_t *parent);
    lv_obj_t *m_img;
    void setSize(int width, int height);
    void setGeometry(int x,int y, int width, int height);
    void setAlign(lv_align_t, int offset_x = 0, int offset_y = 0);
    int m_width{0};
    int m_height{0};
  private:
    lv_obj_t *m_container;
};
} // namespace LVGLVideoOutput
#endif // LVGLVIDEOOUTPUT