#include "lvvideooutput.h"

LVGLVideoOutput::LVVideoOutput::LVVideoOutput(lv_obj_t *parent) {
    m_container = lv_img_create(parent);
    m_img = lv_img_create(m_container);
    lv_img_set_antialias(m_img, false);
    lv_obj_set_size(m_img, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_add_flag(m_img, LV_OBJ_FLAG_FLOATING);
    lv_obj_center(m_img);
}

void LVGLVideoOutput::LVVideoOutput::setSize(int width, int height) {
    lv_obj_set_size(m_container, width, height);
    m_width = width;
    m_height = height;
}

void LVGLVideoOutput::LVVideoOutput::setGeometry(int x, int y, int width, int height) {
    lv_obj_set_size(m_container, width, height);
    lv_obj_set_pos(m_container, x, y);
}

void LVGLVideoOutput::LVVideoOutput::setAlign(lv_align_t align, int offset_x, int offset_y) {
    lv_obj_align(m_container, align, offset_x, offset_y);
}
