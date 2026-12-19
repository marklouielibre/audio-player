#pragma once
#include <cstdio>
#include <cinttypes>
#include <cstring>
#include <algorithm>
#include <string>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "audio_player.h"

#define I2S_LRC_GPIO   GPIO_NUM_25
#define I2S_BCLK_GPIO  GPIO_NUM_26
#define I2S_DIN_GPIO   GPIO_NUM_27

namespace app
{
    enum class eAudioEvent
    {
        PLAYING,
        STOPPED
    };

    class AppAudio;
}

namespace
{
    constexpr char TAG[] = "AppAudio";
    i2s_chan_handle_t s_tx_handle = nullptr;
    app::AppAudio *s_audio_instance = nullptr;
    void audio_player_callback(audio_player_cb_ctx_t *obj);
    esp_err_t i2s_write_cb(const void *audio_buffer, size_t len, size_t *bytes_written, uint32_t timeout_ms);
    esp_err_t i2s_clk_cb(uint32_t rate, uint32_t bits_cfg, i2s_slot_mode_t ch);
    esp_err_t i2s_mute_cb(AUDIO_PLAYER_MUTE_SETTING setting);
}

namespace app
{
    class AppAudio
    {
    private:
        uint8_t m_vol = 50;
        audio_player_state_t m_player_state = AUDIO_PLAYER_STATE_IDLE;
        std::string m_current_file;
        uint32_t m_pending_play_requests = 0;
        SemaphoreHandle_t m_state_mutex = nullptr;
        QueueHandle_t m_event_queue = nullptr;
        bool m_user_muted = false;
        bool m_player_muted = false;

    public:
        void init(void)
        {
            s_audio_instance = this;
            m_event_queue = xQueueCreate(10, sizeof(app::eAudioEvent));
            m_state_mutex = xSemaphoreCreateMutex();
            if (!m_event_queue || !m_state_mutex) {
                ESP_LOGE(TAG, "Failed to create audio synchronization objects");
                return;
            }

            i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
            chan_cfg.dma_desc_num = 8;
            chan_cfg.dma_frame_num = 512;
            chan_cfg.auto_clear = true;
            esp_err_t ret = i2s_new_channel(&chan_cfg, &s_tx_handle, nullptr);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "i2s_new_channel failed: %s", esp_err_to_name(ret));
                return;
            }

            i2s_std_config_t std_cfg = {
                .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(44100),
                .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
                .gpio_cfg = {
                    .mclk = I2S_GPIO_UNUSED,
                    .bclk = I2S_BCLK_GPIO,
                    .ws   = I2S_LRC_GPIO,
                    .dout = I2S_DIN_GPIO,
                    .din  = I2S_GPIO_UNUSED,
                    .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false }
                }
            };
            ret = i2s_channel_init_std_mode(s_tx_handle, &std_cfg);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "i2s_channel_init_std_mode failed: %s", esp_err_to_name(ret));
                return;
            }
            ret = i2s_channel_enable(s_tx_handle);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "i2s_channel_enable failed: %s", esp_err_to_name(ret));
                return;
            }

            audio_player_config_t config = {};
            config.mute_fn = i2s_mute_cb;
            config.clk_set_fn = i2s_clk_cb;
            config.write_fn = i2s_write_cb;
            config.priority = 1;
            config.coreID = 0;

            ret = audio_player_new(config);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "audio_player_new failed: %s", esp_err_to_name(ret));
                return;
            }
            ret = audio_player_callback_register(audio_player_callback, this);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "audio_player_callback_register failed: %s", esp_err_to_name(ret));
            }
        }

        QueueHandle_t getEventQueue(void) const { return m_event_queue; }
        uint8_t getSavedVolume(void) const
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            const uint8_t volume = m_vol;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            return volume;
        }

        bool isUserMuted(void) const
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            const bool muted = m_user_muted;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            return muted;
        }

        bool toggleUserMute(void)
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            m_user_muted = !m_user_muted;
            const bool muted = m_user_muted;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            printf("Mute: %s\n", muted ? "ON" : "OFF");
            return muted;
        }

        void setPlayerMuted(bool muted)
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            m_player_muted = muted;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
        }

        void getOutputSettings(uint8_t &volume, bool &muted) const
        {
            if (m_state_mutex && xSemaphoreTake(m_state_mutex, portMAX_DELAY) == pdTRUE) {
                volume = m_vol;
                muted = m_user_muted || m_player_muted;
                xSemaphoreGive(m_state_mutex);
            } else {
                volume = 0;
                muted = true;
            }
        }

        void togglePlay(const std::string &filename)
        {
            if (!m_state_mutex || xSemaphoreTake(m_state_mutex, portMAX_DELAY) != pdTRUE) return;

            auto sendPlayerRequest = [this](bool stop_request, FILE *fp) {
                esp_err_t request_result = ESP_ERR_INVALID_STATE;
                for (unsigned attempt = 0; attempt < 8; ++attempt) {
                    request_result = stop_request ? audio_player_stop() : audio_player_play(fp);
                    if (request_result == ESP_OK) return request_result;
                    if (attempt + 1 < 8) {
                        xSemaphoreGive(m_state_mutex);
                        vTaskDelay(pdMS_TO_TICKS(10));
                        if (xSemaphoreTake(m_state_mutex, portMAX_DELAY) != pdTRUE) {
                            return ESP_ERR_INVALID_STATE;
                        }
                    }
                }
                return request_result;
            };

            esp_err_t ret = ESP_OK;
            const audio_player_state_t actual_state = audio_player_get_state();
            m_player_state = actual_state;
            const bool same_file = (m_current_file == filename);
            const bool is_playing = (actual_state == AUDIO_PLAYER_STATE_PLAYING);
            const bool is_paused = (actual_state == AUDIO_PLAYER_STATE_PAUSE);
            const bool has_pending_play = (m_pending_play_requests != 0);

            if (same_file && is_playing) {
                ret = audio_player_pause();
            } else if (same_file && is_paused) {
                ret = audio_player_resume();
            } else if (same_file && has_pending_play && actual_state == AUDIO_PLAYER_STATE_IDLE) {
                printf("Stopping: %s\n", filename.c_str());
                ret = sendPlayerRequest(true, nullptr);
                if (ret == ESP_OK) m_current_file.clear();
            } else {
                const bool changing_file = !m_current_file.empty() && !same_file;
                const bool has_previous_track = !m_current_file.empty() || has_pending_play || is_playing || is_paused;

                if (has_previous_track && !same_file) {
                    if (changing_file) {
                        printf("Switching: %s -> %s\n", m_current_file.c_str(), filename.c_str());
                    } else {
                        printf("Switching: <unknown> -> %s\n", filename.c_str());
                    }
                    printf("Stopping: %s\n", m_current_file.empty() ? "<pending track>" : m_current_file.c_str());
                    ret = sendPlayerRequest(true, nullptr);
                    if (ret != ESP_OK) {
                        ESP_LOGW(TAG, "Could not stop previous playback: %s", esp_err_to_name(ret));
                        xSemaphoreGive(m_state_mutex);
                        return;
                    }
                    m_current_file.clear();
                }

                if (actual_state == AUDIO_PLAYER_STATE_SHUTDOWN) {
                    ret = ESP_ERR_INVALID_STATE;
                } else {
                    printf("Opening: %s\n", filename.c_str());
                    FILE *fp = fopen(filename.c_str(), "rb");
                    if (!fp) {
                        printf("Failed to open: %s\n", filename.c_str());
                        ret = ESP_FAIL;
                    } else {
                        ret = sendPlayerRequest(false, fp);
                        if (ret == ESP_OK) {
                            m_current_file = filename;
                            if (m_pending_play_requests < UINT32_MAX) ++m_pending_play_requests;
                        } else {
                            fclose(fp);
                        }
                    }
                }
            }

            if (ret != ESP_OK) {
                ESP_LOGW(TAG, "Playback request was not queued: %s", esp_err_to_name(ret));
            }
            xSemaphoreGive(m_state_mutex);
        }

        uint8_t volumeUp(void)
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            m_vol = static_cast<uint8_t>(std::min<unsigned>(100U, static_cast<unsigned>(m_vol) + 10U));
            const uint8_t volume = m_vol;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            return volume;
        }

        uint8_t volumeDown(void)
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            m_vol = (m_vol >= 10) ? static_cast<uint8_t>(m_vol - 10) : 0;
            const uint8_t volume = m_vol;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            return volume;
        }

        void setState(audio_player_state_t state, audio_player_callback_event_t event)
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            m_player_state = state;
            const bool play_started = event == AUDIO_PLAYER_CALLBACK_EVENT_PLAYING ||
                event == AUDIO_PLAYER_CALLBACK_EVENT_COMPLETED_PLAYING_NEXT;
            if (play_started && m_pending_play_requests != 0) {
                --m_pending_play_requests;
            }
            if (state == AUDIO_PLAYER_STATE_IDLE && m_pending_play_requests == 0) {
                m_current_file.clear();
            }
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
        }

        bool isTrackActive(void) const
        {
            if (!m_state_mutex || xSemaphoreTake(m_state_mutex, portMAX_DELAY) != pdTRUE) return false;
            const audio_player_state_t actual_state = audio_player_get_state();
            const bool active = actual_state == AUDIO_PLAYER_STATE_PLAYING ||
                actual_state == AUDIO_PLAYER_STATE_PAUSE || m_pending_play_requests != 0;
            xSemaphoreGive(m_state_mutex);
            return active;
        }

        audio_player_state_t getState(void) const
        {
            if (m_state_mutex) xSemaphoreTake(m_state_mutex, portMAX_DELAY);
            const audio_player_state_t state = m_player_state;
            if (m_state_mutex) xSemaphoreGive(m_state_mutex);
            return state;
        }
    };
}

namespace
{
    esp_err_t i2s_write_cb(const void *audio_buffer, size_t len, size_t *bytes_written, uint32_t timeout_ms)
    {
        if (bytes_written) *bytes_written = 0;
        if (!s_tx_handle || !audio_buffer || (len % sizeof(int16_t)) != 0) return ESP_ERR_INVALID_ARG;

        size_t count = len / sizeof(int16_t);
        static int16_t scaled[2048];
        const int16_t *src = static_cast<const int16_t *>(audio_buffer);
        uint8_t vol = 50;
        bool muted = false;
        if (s_audio_instance) s_audio_instance->getOutputSettings(vol, muted);
        size_t total_written = 0;
        esp_err_t ret = ESP_OK;
        (void)timeout_ms;
        for (size_t offset = 0; offset < count;)
        {
            const size_t remaining_samples = count - offset;
            const size_t chunk_samples = remaining_samples < 2048 ? remaining_samples : 2048;
            for (size_t i = 0; i < chunk_samples; ++i) {
                scaled[i] = muted ? 0 : static_cast<int16_t>((src[offset + i] * vol) / 100);
            }
            size_t chunk_written = 0;
            ret = i2s_channel_write(s_tx_handle, scaled, chunk_samples * sizeof(int16_t), &chunk_written, 1000);
            total_written += chunk_written;
            if (ret != ESP_OK) {
                printf("I2S WRITE ERR: %s (wrote %u/%u)\n", esp_err_to_name(ret),
                       static_cast<unsigned>(total_written), static_cast<unsigned>(len));
                break;
            }
            offset += chunk_samples;
        }

        if (bytes_written) *bytes_written = total_written;
        return ret;
    }

    esp_err_t i2s_clk_cb(uint32_t rate, uint32_t bits_cfg, i2s_slot_mode_t ch)
    {
        printf("I2S CLK: rate=%lu bits=%lu ch=%d\n", (unsigned long)rate, (unsigned long)bits_cfg, (int)ch);
        if (!s_tx_handle || rate == 0) return ESP_ERR_INVALID_ARG;

        i2s_data_bit_width_t bit_width;
        switch (bits_cfg) {
        case 16: bit_width = I2S_DATA_BIT_WIDTH_16BIT; break;
        case 24: bit_width = I2S_DATA_BIT_WIDTH_24BIT; break;
        case 32: bit_width = I2S_DATA_BIT_WIDTH_32BIT; break;
        default: return ESP_ERR_INVALID_ARG;
        }

        if (ch != I2S_SLOT_MODE_MONO && ch != I2S_SLOT_MODE_STEREO) return ESP_ERR_INVALID_ARG;

        esp_err_t ret = i2s_channel_disable(s_tx_handle);
        if (ret != ESP_OK) return ret;

        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
        i2s_std_slot_config_t slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            bit_width, ch);

        ret = i2s_channel_reconfig_std_clock(s_tx_handle, &clk_cfg);
        if (ret == ESP_OK) ret = i2s_channel_reconfig_std_slot(s_tx_handle, &slot_cfg);

        // Always try to leave TX enabled after a successful disable, including
        // when one of the format reconfiguration calls fails.
        const esp_err_t enable_ret = i2s_channel_enable(s_tx_handle);
        if (ret != ESP_OK) return ret;
        return enable_ret;
    }

    esp_err_t i2s_mute_cb(AUDIO_PLAYER_MUTE_SETTING setting)
    {
        if (s_audio_instance) s_audio_instance->setPlayerMuted(setting == AUDIO_PLAYER_MUTE);
        return ESP_OK;
    }

    void audio_player_callback(audio_player_cb_ctx_t *param)
    {
        app::AppAudio &app_audio = *(reinterpret_cast<app::AppAudio *>(param->user_ctx));
        audio_player_state_t state = audio_player_get_state();
        app_audio.setState(state, param->audio_event);
        app::eAudioEvent evt = (state == AUDIO_PLAYER_STATE_PLAYING)
            ? app::eAudioEvent::PLAYING
            : app::eAudioEvent::STOPPED;
        xQueueSend(app_audio.getEventQueue(), &evt, 0);
    }
}
