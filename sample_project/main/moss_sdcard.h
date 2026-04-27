#pragma once
#include <stdbool.h>
#include <stdint.h>

// ── TF 卡 SPI 引脚（与板载 LCD 共用总线，LCD 不使用时无冲突）────────────
// 若 CS 引脚不对，只需修改 SD_PIN_CS 这一行即可
#define SD_PIN_MOSI  11
#define SD_PIN_MISO  13
#define SD_PIN_CLK   12
#define SD_PIN_CS    10   // ← TF_CS：请对照原理图确认，ATK_DNESP32S3 V1.2 通常为 IO10

// ── 公开接口 ─────────────────────────────────────────────────────────────────
// 初始化 SPI 总线并挂载 FAT 文件系统，返回 true=成功
bool moss_sdcard_init(void);

// SD 卡是否已就绪
bool moss_sdcard_is_ready(void);

// 写入每小时温湿度汇总（追加到 /sdcard/gN.csv）
// group_idx: 0-7, elapsed_sec: 距实验起点的秒数
void moss_sdcard_write_hourly(int group_idx, uint32_t elapsed_sec,
                              int day, float temp, float hum);

// 写入一条告警/事件记录（追加到 /sdcard/events.csv）
void moss_sdcard_write_event(uint8_t group, uint8_t evt_type,
                             uint32_t elapsed_sec, float value);
