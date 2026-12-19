#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c.h"
#include "ssd1306.h"
#include "AppButton.hpp"
#include "AppNav.hpp"
#include "AppAudio.hpp"

#define I2C_MASTER_SCL_IO  GPIO_NUM_22
#define I2C_MASTER_SDA_IO  GPIO_NUM_21
#define I2C_MASTER_NUM     I2C_NUM_0

namespace app
{
    class AppUi
    {
    private:
        bool m_playlist_active = true;
        bool m_is_playing = false;
        app::AppAudio *m_app_audio = nullptr;
        app::AppButton *m_app_button = nullptr;
        app::AppNav m_nav;
        ssd1306_handle_t m_oled = nullptr;

        static std::string makeAudioPath(const std::string &filename)
        {
            return std::string("/spiffs/") + filename;
        }

        void drawVolumeBar(void)
        {
            const uint8_t volume = m_app_audio->getSavedVolume();
            const uint8_t bar_left = 0;
            const uint8_t bar_top = 54;
            const uint8_t bar_right = 80;
            const uint8_t bar_bottom = 63;
            const uint8_t inner_width = static_cast<uint8_t>(bar_right - bar_left - 3);
            const uint8_t filled_width = static_cast<uint8_t>(
                (static_cast<unsigned>(volume) * inner_width + 99U) / 100U);

            if (filled_width != 0) {
                ssd1306_fill_rectangle(m_oled, bar_left + 2, bar_top + 2,
                    bar_left + 1 + filled_width, bar_bottom - 2, 1);
            }
            ssd1306_draw_line(m_oled, bar_left, bar_top, bar_right, bar_top);
            ssd1306_draw_line(m_oled, bar_left, bar_bottom, bar_right, bar_bottom);
            ssd1306_draw_line(m_oled, bar_left, bar_top, bar_left, bar_bottom);
            ssd1306_draw_line(m_oled, bar_right, bar_top, bar_right, bar_bottom);

            char volume_text[5];
            snprintf(volume_text, sizeof(volume_text), "%u%%", static_cast<unsigned>(volume));
            ssd1306_draw_string(m_oled, 92, 52, (const uint8_t *)volume_text, 12, 1);
        }

        void render(void)
        {
            ssd1306_clear_screen(m_oled, 0x00);

            char line[32];
            snprintf(line, sizeof(line), "AUDIO %s", m_playlist_active ? "[*LIST*]" : "[*VOL*]");
            ssd1306_draw_string(m_oled, 0, 0, (const uint8_t *)line, 12, 1);
            if (m_app_audio->isUserMuted()) {
                ssd1306_draw_string(m_oled, 98, 0, (const uint8_t *)"MUTE", 12, 1);
            }

            snprintf(line, sizeof(line), "> %s", m_nav.getCurrent().animal.c_str());
            ssd1306_draw_string(m_oled, 0, 18, (const uint8_t *)line, 16, 1);

            snprintf(line, sizeof(line), "<  %s  >", m_is_playing ? "PAUSE" : "PLAY ");
            ssd1306_draw_string(m_oled, 16, 38, (const uint8_t *)line, 12, 1);

            drawVolumeBar();

            ssd1306_refresh_gram(m_oled);
        }

        void toggleControl(void)
        {
            m_playlist_active = !m_playlist_active;
            render();
        }

        void changeTrack(bool next)
        {
            const std::string previous_audio = m_nav.getCurrent().audio;
            const bool was_active = m_app_audio->isTrackActive();
            const app::Animal_t &track = next ? m_nav.next() : m_nav.prev();
            if (was_active && track.audio != previous_audio) {
                m_app_audio->togglePlay(makeAudioPath(track.audio));
            }
            render();
        }

        void handleButtonEvent(app::eBtnEvent &btn_evt)
        {
            switch (btn_evt)
            {
            case app::eBtnEvent::M_DCLICK:
                toggleControl();
                break;
            case app::eBtnEvent::M_CLICK:
                if (m_playlist_active)
                    m_app_audio->togglePlay(makeAudioPath(m_nav.getCurrent().audio));
                else
                    m_app_audio->toggleUserMute();
                render();
                break;
            case app::eBtnEvent::MUTE_CLICK:
                m_app_audio->toggleUserMute();
                render();
                break;
            case app::eBtnEvent::L_RELEASED:
                if (m_playlist_active)
                    changeTrack(false);
                else
                {
                    m_app_audio->volumeDown();
                    render();
                }
                break;
            case app::eBtnEvent::R_RELEASED:
                if (m_playlist_active)
                    changeTrack(true);
                else
                {
                    m_app_audio->volumeUp();
                    render();
                }
                break;
            default:
                break;
            }
        }

        void handleAudioEvent(app::eAudioEvent &evt)
        {
            m_is_playing = (evt == app::eAudioEvent::PLAYING);
            render();
        }

        static void buttonEventTask(void *param)
        {
            AppUi *ui = static_cast<AppUi *>(param);
            app::eBtnEvent evt;
            while (true)
            {
                xQueueReceive(ui->m_app_button->getEventQueue(), &evt, portMAX_DELAY);
                ui->handleButtonEvent(evt);
            }
        }

        static void audioEventTask(void *param)
        {
            AppUi *ui = static_cast<AppUi *>(param);
            app::eAudioEvent evt;
            while (true)
            {
                xQueueReceive(ui->m_app_audio->getEventQueue(), &evt, portMAX_DELAY);
                ui->handleAudioEvent(evt);
            }
        }

    public:
        void init(app::AppButton *button, app::AppAudio *audio)
        {
            m_app_button = button;
            m_app_audio = audio;

            i2c_config_t conf = {};
            conf.mode = I2C_MODE_MASTER;
            conf.sda_io_num = I2C_MASTER_SDA_IO;
            conf.scl_io_num = I2C_MASTER_SCL_IO;
            conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
            conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
            conf.master.clk_speed = 400000;
            i2c_param_config(I2C_MASTER_NUM, &conf);
            i2c_driver_install(I2C_MASTER_NUM, conf.mode, 0, 0, 0);

            m_oled = ssd1306_create(I2C_MASTER_NUM, SSD1306_I2C_ADDRESS);
            ssd1306_clear_screen(m_oled, 0x00);

            m_nav.init();
            render();

            xTaskCreate(buttonEventTask, "btn_evt", 3 * 1024, this, 3, nullptr);
            xTaskCreate(audioEventTask, "audio_evt", 3 * 1024, this, 3, nullptr);
        }
    };
}
