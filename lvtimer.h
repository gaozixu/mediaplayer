#include <functional>
#include <iostream>
#include <lvgl/lvgl.h>
#include <string>

namespace LVGLTimer {
class LVTimer {
public:
    LVTimer(std::function<void()> callback, uint32_t period) {
        m_callback = callback;

        m_timer = lv_timer_create(
            [](lv_timer_t *timer) {
                LVTimer *self = static_cast<LVTimer *>(timer->user_data);
                if (self && self->m_callback) {
                    self->m_callback();
                }
            },
            period,
            this // ✅ 正确：传递 this 作为 user_data
        );

        if (!m_timer) {
            std::cerr << "Failed to create LVGL timer!" << std::endl;
        }
    }

    ~LVTimer() {
        if (m_timer) lv_timer_del(m_timer);
    }

private:
    lv_timer_t *m_timer = nullptr;
    std::function<void()> m_callback;
};
} // namespace LVGLTimer
