#pragma once
#include "halo.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace dial {
// One outstanding job owned by the main task. The worker only sees immutable
// scene data, its own scratch, and distinct framebuffer rows. Never queue an
// old vehicle reading behind another frame. Link and IMU tasks take priority.
class HaloWorker {
    TaskHandle_t task_ = nullptr;
    SemaphoreHandle_t done_ = nullptr;
    halo::DrawBand draw_ = nullptr;
    void *arg_ = nullptr;
    void loop() {
        for (;;) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            draw_(arg_, 1);
            xSemaphoreGive(done_);
        }
    }
    HaloWorker() {
        done_ = xSemaphoreCreateBinary();
        if (done_ && xTaskCreatePinnedToCore([](void *p) { static_cast<HaloWorker *>(p)->loop(); }, "halo-band",
                                             6144, this, 4, &task_, 1) != pdPASS) {
            vSemaphoreDelete(done_);
            done_ = nullptr;
        }
    }

  public:
    static void dispatch(halo::DrawBand draw, void *arg) {
        static HaloWorker self;
        if (!self.done_) {
            draw(arg, 0);
            draw(arg, 1);
            return;
        }
        self.draw_ = draw;
        self.arg_ = arg;
        xTaskNotifyGive(self.task_);
        draw(arg, 0);
        xSemaphoreTake(self.done_, portMAX_DELAY);
    }
};
} // namespace dial
