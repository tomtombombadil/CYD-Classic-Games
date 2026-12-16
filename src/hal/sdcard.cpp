#include "sdcard.h"

#include <Arduino.h>
#include "boards/board_select.h"

#if BOARD_SD_USABLE && defined(BOARD_SD_MMC)

// SD slot on the SDMMC bus, 4 data lines
#include <SD_MMC.h>

namespace {
bool mounted = false;
bool pins_set = false;
}

bool sd_begin()
{
    if (mounted) return true;
    if (!pins_set) {
        pins_set = SD_MMC.setPins(BOARD_PIN_SD_CLK, BOARD_PIN_SD_CMD, BOARD_PIN_SD_D0,
                                  BOARD_PIN_SD_D1, BOARD_PIN_SD_D2, BOARD_PIN_SD_D3);
        if (!pins_set) return false;
    }
    mounted = SD_MMC.begin("/sdcard", false);   // false = 4-bit
    if (mounted) {
        Serial.printf("[sd] card mounted, %llu MB\n", (unsigned long long)(SD_MMC.cardSize() >> 20));
    }
    return mounted;
}

fs::FS& sd_fs() { return SD_MMC; }

void sd_lost()
{
    if (!mounted) return;
    SD_MMC.end();
    mounted = false;
    Serial.println("[sd] card unavailable");
}

#elif BOARD_SD_USABLE && defined(BOARD_SD_SHARED_SPI)

// SD slot on the display's SPI bus (the reTerminal Sticky). The e-paper
// driver owns that bus through ESP-IDF's SPI master driver, so the card
// joins it the same way (ESP-IDF sdspi + FAT, as Seeed's examples do) -
// Arduino's SD library drives the SPI hardware directly and would fight it.
// The mounted card is handed out as an fs::FS through Arduino's VFS glue.
#include <driver/sdspi_host.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <vfs_api.h>

namespace {

constexpr const char* kMount = "/sd";

class CardFS : public fs::FS {
public:
    CardFS() : FS(FSImplPtr(new VFSImpl())) {}
    void at(const char* path) { _impl->mountpoint(path); }
};

CardFS        card_fs;
sdmmc_card_t* card = nullptr;

bool card_in()
{
    pinMode(STICKY_PIN_SD_DETECT, INPUT_PULLUP);
    return digitalRead(STICKY_PIN_SD_DETECT) == LOW;
}

} // namespace

bool sd_begin()
{
    if (card) return true;
    if (!card_in()) return false;              // cheap: nothing to try without a card
    pinMode(STICKY_PIN_SD_EN, OUTPUT);
    digitalWrite(STICKY_PIN_SD_EN, HIGH);      // card power on
    delay(100);

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = 20000;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = SPI2_HOST;
    dev.gpio_cs = gpio_num_t(STICKY_PIN_SD_CS);
    esp_vfs_fat_sdmmc_mount_config_t mount = {};
    mount.format_if_mount_failed = false;
    mount.max_files = 4;
    mount.allocation_unit_size = 16 * 1024;
    const esp_err_t err = esp_vfs_fat_sdspi_mount(kMount, &host, &dev, &mount, &card);
    if (err != ESP_OK) {
        card = nullptr;
        digitalWrite(STICKY_PIN_SD_EN, LOW);
        Serial.printf("[sd] mount failed: %s\n", esp_err_to_name(err));
        return false;
    }
    card_fs.at(kMount);
    Serial.printf("[sd] card mounted, %llu MB\n",
                  (unsigned long long)card->csd.capacity * card->csd.sector_size >> 20);
    return true;
}

fs::FS& sd_fs() { return card_fs; }

void sd_lost()
{
    if (!card) return;
    esp_vfs_fat_sdcard_unmount(kMount, card);
    card = nullptr;
    digitalWrite(STICKY_PIN_SD_EN, LOW);
    Serial.println("[sd] card unavailable");
}

#elif BOARD_SD_USABLE

#include <SD.h>
#include <SPI.h>

namespace {
SPIClass sd_spi(VSPI);
bool     mounted = false;
bool     spi_started = false;
}

bool sd_begin()
{
    if (mounted) return true;
    if (!spi_started) {
        sd_spi.begin(BOARD_PIN_SD_SCK, BOARD_PIN_SD_MISO, BOARD_PIN_SD_MOSI, BOARD_PIN_SD_CS);
        spi_started = true;
    }
    mounted = SD.begin(BOARD_PIN_SD_CS, sd_spi, 20000000);
    if (mounted) {
        Serial.printf("[sd] card mounted, %llu MB\n", (unsigned long long)(SD.cardSize() >> 20));
    }
    return mounted;
}

fs::FS& sd_fs() { return SD; }

void sd_lost()
{
    if (!mounted) return;
    SD.end();
    mounted = false;
    Serial.println("[sd] card unavailable");
}

#else  // no usable SD slot on this board

#include <LittleFS.h>

bool sd_begin() { return false; }
fs::FS& sd_fs() { return LittleFS; }   // never used: sd_begin() is false
void sd_lost() {}

#endif
