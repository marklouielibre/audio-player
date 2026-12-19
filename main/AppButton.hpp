#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"

#define BTN_LEFT_GPIO   GPIO_NUM_32
#define BTN_MID_GPIO    GPIO_NUM_33
#define BTN_RIGHT_GPIO  GPIO_NUM_14
#define BTN_MUTE_GPIO   GPIO_NUM_23

namespace app
{
    enum class eBtnEvent
    {
        L_PRESSED,
        L_RELEASED,
        M_CLICK,
        M_DCLICK,
        R_PRESSED,
        R_RELEASED,
        MUTE_CLICK
    };

    class AppButton
    {
    private:
        QueueHandle_t m_event_queue = NULL;

        static void btnTask(void *param)
        {
            AppButton *self = static_cast<AppButton *>(param);
            bool stableL = gpio_get_level(BTN_LEFT_GPIO);
            bool stableM = gpio_get_level(BTN_MID_GPIO);
            bool stableR = gpio_get_level(BTN_RIGHT_GPIO);
            bool stableMute = gpio_get_level(BTN_MUTE_GPIO);
            bool candidateL = stableL, candidateM = stableM, candidateR = stableR;
            bool candidateMute = stableMute;
            TickType_t candidateLSince = xTaskGetTickCount();
            TickType_t candidateMSince = candidateLSince;
            TickType_t candidateRSince = candidateLSince;
            TickType_t candidateMuteSince = candidateLSince;
            TickType_t lastMidPress = 0;
            bool waitingDouble = false;
            bool mutePressPending = false;
            const TickType_t debounceTicks = pdMS_TO_TICKS(40);

            while (true)
            {
                const TickType_t now = xTaskGetTickCount();
                const bool rawL = gpio_get_level(BTN_LEFT_GPIO);
                const bool rawM = gpio_get_level(BTN_MID_GPIO);
                const bool rawR = gpio_get_level(BTN_RIGHT_GPIO);
                const bool rawMute = gpio_get_level(BTN_MUTE_GPIO);

                if (rawL != candidateL) {
                    candidateL = rawL;
                    candidateLSince = now;
                } else if (candidateL != stableL && (now - candidateLSince) >= debounceTicks) {
                    stableL = candidateL;
                    if (stableL) { eBtnEvent e = eBtnEvent::L_RELEASED; xQueueSend(self->m_event_queue, &e, 0); }
                    else { eBtnEvent e = eBtnEvent::L_PRESSED; xQueueSend(self->m_event_queue, &e, 0); }
                }

                if (rawR != candidateR) {
                    candidateR = rawR;
                    candidateRSince = now;
                } else if (candidateR != stableR && (now - candidateRSince) >= debounceTicks) {
                    stableR = candidateR;
                    if (stableR) { eBtnEvent e = eBtnEvent::R_RELEASED; xQueueSend(self->m_event_queue, &e, 0); }
                    else { eBtnEvent e = eBtnEvent::R_PRESSED; xQueueSend(self->m_event_queue, &e, 0); }
                }

                if (rawMute != candidateMute) {
                    candidateMute = rawMute;
                    candidateMuteSince = now;
                } else if (candidateMute != stableMute && (now - candidateMuteSince) >= debounceTicks) {
                    stableMute = candidateMute;
                    if (!stableMute) {
                        mutePressPending = true;
                    } else if (mutePressPending) {
                        mutePressPending = false;
                        eBtnEvent e = eBtnEvent::MUTE_CLICK;
                        xQueueSend(self->m_event_queue, &e, 0);
                    }
                }

                if (rawM != candidateM) {
                    candidateM = rawM;
                    candidateMSince = now;
                } else if (candidateM != stableM && (now - candidateMSince) >= debounceTicks) {
                    stableM = candidateM;
                    if (!stableM)
                    {
                        if (waitingDouble && (now - lastMidPress) < pdMS_TO_TICKS(350))
                        {
                            waitingDouble = false;
                            eBtnEvent e = eBtnEvent::M_DCLICK;
                            xQueueSend(self->m_event_queue, &e, 0);
                        }
                        else
                        {
                            waitingDouble = true;
                            lastMidPress = now;
                        }
                    }
                }

                if (waitingDouble && (now - lastMidPress) >= pdMS_TO_TICKS(350))
                {
                    waitingDouble = false;
                    eBtnEvent e = eBtnEvent::M_CLICK;
                    xQueueSend(self->m_event_queue, &e, 0);
                }

                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }

    public:
        void init(void)
        {
            m_event_queue = xQueueCreate(10, sizeof(app::eBtnEvent));

            gpio_config_t io_conf = {};
            io_conf.pin_bit_mask = (1ULL << BTN_LEFT_GPIO) | (1ULL << BTN_MID_GPIO) |
                (1ULL << BTN_RIGHT_GPIO) | (1ULL << BTN_MUTE_GPIO);
            io_conf.mode = GPIO_MODE_INPUT;
            io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.intr_type = GPIO_INTR_DISABLE;
            gpio_config(&io_conf);

            xTaskCreate(btnTask, "btn_task", 2048, this, 3, nullptr);
        }

        QueueHandle_t getEventQueue(void) const { return m_event_queue; }
    };
}
