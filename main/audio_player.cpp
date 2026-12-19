#include "esp_spiffs.h"
#include "AppButton.hpp"
#include "AppAudio.hpp"
#include "AppUi.hpp"

namespace
{
    app::AppButton m_app_btn;
    app::AppAudio m_app_audio;
    app::AppUi m_app_ui;
}

extern "C" void app_main(void)
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = "storage",
        .max_files = 10,
        .format_if_mount_failed = false
    };
    esp_vfs_spiffs_register(&conf);

    m_app_btn.init();
    m_app_audio.init();
    m_app_ui.init(&m_app_btn, &m_app_audio);
}
