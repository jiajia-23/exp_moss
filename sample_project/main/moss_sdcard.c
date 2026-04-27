// moss_sdcard.c — TF 卡 SPI 驱动 + FAT 文件存储
#include "moss_sdcard.h"
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/spi_common.h"
#include "driver/sdspi_host.h"

#define TAG         "SDCARD"
#define MOUNT_POINT "/sdcard"
#define SD_SPI_HOST SPI2_HOST

static bool           sd_ready = false;
static sdmmc_card_t  *s_card   = NULL;

// ── 初始化 ────────────────────────────────────────────────────────────────────
bool moss_sdcard_init(void) {
    // 1. 配置 SPI 总线（MOSI/MISO/CLK）
    spi_bus_config_t bus_cfg = {
        .mosi_io_num     = SD_PIN_MOSI,
        .miso_io_num     = SD_PIN_MISO,
        .sclk_io_num     = SD_PIN_CLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = 4096,
    };
    esp_err_t ret = spi_bus_initialize(SD_SPI_HOST, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI总线初始化失败: %s", esp_err_to_name(ret));
        return false;
    }

    // 2. FAT 挂载参数
    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = true,   // 新卡或损坏时自动格式化为 FAT32
        .max_files              = 5,
        .allocation_unit_size   = 16 * 1024,
    };

    // 3. SPI 设备：CS 引脚
    sdmmc_host_t host          = SDSPI_HOST_DEFAULT();
    host.slot                  = SD_SPI_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs               = SD_PIN_CS;
    slot.host_id               = SD_SPI_HOST;

    // 4. 挂载
    ret = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot, &mount_cfg, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD 卡挂载失败: %s", esp_err_to_name(ret));
        ESP_LOGE(TAG, "请检查：① TF 卡是否插好  ② CS 引脚是否正确 (当前: IO%d)", SD_PIN_CS);
        sd_ready = false;
        return false;
    }

    sd_ready = true;
    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD 卡挂载成功，挂载路径: %s", MOUNT_POINT);
    return true;
}

bool moss_sdcard_is_ready(void) { return sd_ready; }

// ── 辅助：检查文件是否已存在（用于决定是否写表头）────────────────────────────
static bool file_exists(const char *path) {
    FILE *f = fopen(path, "r");
    if (f) { fclose(f); return true; }
    return false;
}

// ── 写每小时温湿度汇总 ────────────────────────────────────────────────────────
// 输出到 /sdcard/g1.csv ~ /sdcard/g8.csv
// 格式（标准 CSV，可直接用 Excel / Python pandas 打开）:
//   elapsed_sec,day,temp_c,hum_pct
void moss_sdcard_write_hourly(int group_idx, uint32_t elapsed_sec,
                              int day, float temp, float hum) {
    if (!sd_ready) return;

    char path[32];
    snprintf(path, sizeof(path), "%s/g%d.csv", MOUNT_POINT, group_idx + 1);

    bool need_header = !file_exists(path);
    FILE *f = fopen(path, "a");
    if (!f) {
        ESP_LOGE(TAG, "无法写入: %s", path);
        return;
    }
    if (need_header) {
        fprintf(f, "elapsed_sec,day,temp_c,hum_pct\n");
    }
    fprintf(f, "%lu,%d,%.1f,%.1f\n", (unsigned long)elapsed_sec, day, temp, hum);
    fclose(f);
    ESP_LOGD(TAG, "SD写入 舱室%d: %lu秒 Day%d %.1f°C %.1f%%",
             group_idx + 1, (unsigned long)elapsed_sec, day, temp, hum);
}

// ── 写告警/事件记录 ───────────────────────────────────────────────────────────
// 输出到 /sdcard/events.csv
// 格式：elapsed_sec,group,evt_type,value
void moss_sdcard_write_event(uint8_t group, uint8_t evt_type,
                             uint32_t elapsed_sec, float value) {
    if (!sd_ready) return;

    const char *path = MOUNT_POINT "/events.csv";
    bool need_header = !file_exists(path);
    FILE *f = fopen(path, "a");
    if (!f) return;
    if (need_header) {
        fprintf(f, "elapsed_sec,group,evt_type,value\n");
    }
    fprintf(f, "%lu,%d,%d,%.2f\n",
            (unsigned long)elapsed_sec, group, evt_type, value);
    fclose(f);
}
