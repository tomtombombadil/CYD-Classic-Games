// reTerminal Sticky: the sensors on the second I2C bus, read for About and
// for the e-paper's waveform temperature. Uses LovyanGFX's I2C functions
// (the touch uses them too) - never Wire next to them.
//   SHT40 0x44 temperature + humidity, BQ27220 0x55 fuel gauge,
//   PCF8563 0x51 clock, LSM6DS3TR-C 0x6A accelerometer
#include "boards/board_select.h"

#ifdef STICKY_PIN_POWER_HOLD

#include <Arduino.h>

namespace {

constexpr int      kPort = STICKY_SENSOR_I2C_PORT;
constexpr uint32_t kHz = 100000;
constexpr uint8_t  kSht40 = 0x44, kGauge = 0x55, kRtc = 0x51, kImu = 0x6A;
bool started = false;
bool imu_on = false;

bool read_regs(uint8_t addr, uint8_t reg, uint8_t* buf, size_t n)
{
    return lgfx::i2c::transactionWriteRead(kPort, addr, &reg, 1, buf, n, kHz).has_value();
}

bool write_reg(uint8_t addr, uint8_t reg, uint8_t v)
{
    const uint8_t d[2] = {reg, v};
    return lgfx::i2c::transactionWrite(kPort, addr, d, 2, kHz).has_value();
}

bool read16(uint8_t addr, uint8_t reg, int16_t* v)
{
    uint8_t b[2];
    if (!read_regs(addr, reg, b, 2)) return false;
    *v = int16_t(b[0] | b[1] << 8);
    return true;
}

// SHT40: one high-precision measurement (0xFD), ~9 ms
bool sht40(float* c, float* rh)
{
    const uint8_t cmd = 0xFD;
    if (!lgfx::i2c::transactionWrite(kPort, kSht40, &cmd, 1, kHz).has_value()) return false;
    delay(10);
    uint8_t b[6];
    if (!lgfx::i2c::transactionRead(kPort, kSht40, b, 6, kHz).has_value()) return false;
    const uint16_t t = b[0] << 8 | b[1], h = b[3] << 8 | b[4];
    *c = -45.0f + 175.0f * t / 65535.0f;
    float r = -6.0f + 125.0f * h / 65535.0f;
    *rh = r < 0 ? 0 : r > 100 ? 100 : r;
    return true;
}

uint8_t bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

} // namespace

void sticky_sensors_begin()
{
    if (started) return;
    lgfx::i2c::init(kPort, STICKY_PIN_SENSOR_SDA, STICKY_PIN_SENSOR_SCL);
    pinMode(STICKY_PIN_EXT_POWER, INPUT);
    // Charging allowed (EN_BAT_CHGn low), as Seeed's charger setup does
    pinMode(STICKY_PIN_CHARGE_EN, OUTPUT);
    digitalWrite(STICKY_PIN_CHARGE_EN, LOW);
    // Accelerometer on: 104 Hz, +-2 g (CTRL1_XL), if it answers WHO_AM_I
    uint8_t who = 0;
    imu_on = read_regs(kImu, 0x0F, &who, 1) && who == 0x6A && write_reg(kImu, 0x10, 0x40);
    started = true;
}

bool sticky_sensors_temperature(float* celsius)
{
    sticky_sensors_begin();
    float rh;
    return sht40(celsius, &rh);
}

void sticky_sensors_info(char* out, size_t cap)
{
    sticky_sensors_begin();
    int n = 0;
    auto add = [&](const char* fmt, auto... a) {
        if (n >= 0 && size_t(n) < cap) n += snprintf(out + n, cap - n, fmt, a...);
    };
    if (cap) out[0] = 0;

    // Battery (BQ27220: state of charge %, voltage mV, current mA)
    int16_t soc, mv, ma;
    if (read16(kGauge, 0x2C, &soc) && read16(kGauge, 0x08, &mv) && read16(kGauge, 0x0C, &ma)) {
        add("Battery: %d %%, %.2f V, %d mA", soc, mv / 1000.0f, ma);
    } else {
        add("Battery: no answer");
    }
    // Seeed's dashboard counts USB power as charging
    add("\nPower: %s", digitalRead(STICKY_PIN_EXT_POWER) == HIGH ? "USB (charging)" : "battery");

    float c, rh;
    if (sht40(&c, &rh)) add("\nRoom: %.1f C, %.0f %% humidity", c, rh);
    else add("\nRoom: no answer");

    // Clock (PCF8563): seconds .. year from register 2; bit 7 of the
    // seconds = the clock stopped since its power went (time not valid)
    uint8_t t[7];
    if (read_regs(kRtc, 0x02, t, 7)) {
        add("\nClock: 20%02u-%02u-%02u %02u:%02u:%02u%s", bcd(t[6]), bcd(t[5] & 0x1F), bcd(t[3] & 0x3F),
            bcd(t[2] & 0x3F), bcd(t[1] & 0x7F), bcd(t[0] & 0x7F), (t[0] & 0x80) ? " (not set)" : "");
    } else {
        add("\nClock: no answer");
    }

    // Tilt: gravity along the accelerometer's axes, in g (LSM6DS3TR-C OUTX_L_XL)
    int16_t ax, ay, az;
    if (imu_on && read16(kImu, 0x28, &ax) && read16(kImu, 0x2A, &ay) && read16(kImu, 0x2C, &az)) {
        add("\nTilt: x %.2f  y %.2f  z %.2f g", ax * 0.061f / 1000, ay * 0.061f / 1000, az * 0.061f / 1000);
    } else {
        add("\nTilt: no answer");
    }
}

#endif // STICKY_PIN_POWER_HOLD
