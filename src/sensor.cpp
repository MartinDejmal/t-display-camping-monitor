#include "sensor.h"
#include "pins.h"
#include <Wire.h>
#include <math.h>
#include <driver/gpio.h>
namespace {
uint8_t shtCrc(const uint8_t *bytes) {
    uint8_t crc = 0xff;
    for (int i = 0; i < 2; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc << 1) ^ ((crc & 0x80) ? 0x31 : 0);
    }
    return crc;
}
bool readSht(uint8_t address, uint8_t command, uint8_t waitMs, uint8_t (&data)[6]) {
    Wire.beginTransmission(address);
    Wire.write(command);
    if (Wire.endTransmission() != 0) return false;
    delay(waitMs);
    if (Wire.requestFrom(address, static_cast<uint8_t>(sizeof(data))) != sizeof(data)) return false;
    for (auto &byte : data) byte = Wire.read();
    return shtCrc(data) == data[2] && shtCrc(data + 3) == data[5];
}
bool readRegister(uint8_t address, uint8_t reg, uint8_t &value) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(address, static_cast<uint8_t>(1)) != 1) return false;
    value = Wire.read();
    return true;
}
bool checkLines(int sdaPin, int sclPin, String &error) {
    const auto sda = static_cast<gpio_num_t>(sdaPin), scl = static_cast<gpio_num_t>(sclPin);
    for (auto pin : {sda, scl}) {
        gpio_hold_dis(pin);
        gpio_reset_pin(pin);
        gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
        gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
        gpio_set_level(pin, 1);
    }
    delay(2);
    auto levels = [&](const char *label) {
        Serial.printf("[GPIO] SDA=%d SCL=%d %s: %d/%d\n", sdaPin, sclPin, label,
            gpio_get_level(sda), gpio_get_level(scl));
    };
    levels("released");
    if (!gpio_get_level(sda) || !gpio_get_level(scl)) {
        error = !gpio_get_level(scl) ? "SCL held LOW" : "SDA held LOW";
        gpio_set_direction(sda, GPIO_MODE_INPUT);
        gpio_set_direction(scl, GPIO_MODE_INPUT);
        Serial.printf("[I2C] %s; communication stopped\n", error.c_str());
        return false;
    }
    gpio_set_level(sda, 0); delayMicroseconds(50); levels("SDA driven LOW");
    bool sdaLow = gpio_get_level(sda) == 0;
    gpio_set_level(sda, 1);
    gpio_set_level(scl, 0); delayMicroseconds(50); levels("SCL driven LOW");
    bool sclLow = gpio_get_level(scl) == 0;
    gpio_set_level(scl, 1);
    if (!sdaLow || !sclLow) {
        error = !sdaLow ? "SDA pin stays HIGH" : "SCL pin stays HIGH";
        gpio_set_direction(sda, GPIO_MODE_INPUT);
        gpio_set_direction(scl, GPIO_MODE_INPUT);
        Serial.printf("[I2C] %s; communication stopped until reset or explicit 'i' diagnostic\n", error.c_str());
        return false;
    }
    return true;
}
bool softwareProbe(int sdaPin, int sclPin, String &error) {
    if (!checkLines(sdaPin, sclPin, error)) return false;
    const auto sda = static_cast<gpio_num_t>(sdaPin), scl = static_cast<gpio_num_t>(sclPin);
    auto clockHigh = [&]() {
        gpio_set_level(scl, 1);
        uint32_t start = micros();
        while (!gpio_get_level(scl) && micros() - start < 2000) delayMicroseconds(5);
        delayMicroseconds(20);
        return gpio_get_level(scl) != 0;
    };
    auto start = [&]() {
        gpio_set_level(sda, 1); clockHigh();
        gpio_set_level(sda, 0); delayMicroseconds(20); gpio_set_level(scl, 0);
    };
    auto stop = [&]() {
        gpio_set_level(sda, 0); delayMicroseconds(20); clockHigh();
        gpio_set_level(sda, 1); delayMicroseconds(20);
    };
    auto write = [&](uint8_t value) {
        for (int bit = 7; bit >= 0; --bit) {
            gpio_set_level(sda, (value >> bit) & 1); delayMicroseconds(20);
            if (!clockHigh()) { gpio_set_level(scl, 0); return false; }
            gpio_set_level(scl, 0);
        }
        gpio_set_level(sda, 1); delayMicroseconds(20);
        bool raised = clockHigh();
        bool ack = raised && !gpio_get_level(sda);
        gpio_set_level(scl, 0); delayMicroseconds(20);
        return ack;
    };
    // Nine clocks + STOP also release a slave interrupted in a previous read.
    for (int i = 0; i < 9; ++i) { gpio_set_level(scl, 0); delayMicroseconds(20); clockHigh(); }
    stop();
    for (uint8_t address : {0x76, 0x77}) {
        start();
        bool ack = write(address << 1);
        bool reg = ack && write(0xd0);
        uint8_t id = 0;
        bool read = false;
        if (reg) {
            start();
            read = write((address << 1) | 1);
            if (read) {
                gpio_set_level(sda, 1);
                for (int i = 0; i < 8; ++i) {
                    delayMicroseconds(20); clockHigh();
                    id = (id << 1) | gpio_get_level(sda); gpio_set_level(scl, 0);
                }
                gpio_set_level(sda, 1); clockHigh(); gpio_set_level(scl, 0); // NACK
            }
        }
        stop();
        Serial.printf("[SOFT-I2C] SDA=%d SCL=%d address=0x%02X ACK=%s chipID_read=%s ID=0x%02X\n",
            sdaPin, sclPin, address, ack ? "yes" : "no", read ? "ok" : "failed", id);
    }
    gpio_set_direction(sda, GPIO_MODE_INPUT);
    gpio_set_direction(scl, GPIO_MODE_INPUT);
    return true;
}
}
void Sensor::begin() {
    if (lineFault_) return;
    Wire.end();
    address_ = 0;
    type_ = SensorType::None;
    detectedAddress_ = chipId_ = 0;
    if (!checkLines(PIN_I2C_SDA, PIN_I2C_SCL, error_)) { lineFault_ = true; return; }
    if (!Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000)) { error_ = "I2C driver start failed"; return; }
    Wire.setTimeOut(50);
    error_ = "No I2C response";
    for (uint8_t addr : {0x44, 0x45, 0x46}) {
        uint8_t serial[6];
        if (!readSht(addr, 0x89, 2, serial)) continue;
        address_ = detectedAddress_ = addr;
        type_ = SensorType::Sht40;
        error_ = "";
        Serial.printf("[sensor] 0x%02X SHT40: serial response CRC OK\n", addr);
        return;
    }
    Serial.printf("[BME] probe SDA=%d SCL=%d levels=%d/%d\n", PIN_I2C_SDA, PIN_I2C_SCL,
        digitalRead(PIN_I2C_SDA), digitalRead(PIN_I2C_SCL));
    for (uint8_t addr : {0x76, 0x77}) {
        Wire.beginTransmission(addr);
        uint8_t code = Wire.endTransmission();
        if (code != 0) { Serial.printf("[BME] 0x%02X no ACK (Wire=%u)\n", addr, code); continue; }
        detectedAddress_ = addr;
        if (!readRegister(addr, 0xd0, chipId_)) {
            error_ = "Chip ID read failed";
            Serial.printf("[BME] 0x%02X ACK, chip ID read failed\n", addr);
            continue;
        }
        type_ = sensorTypeFromId(chipId_);
        Serial.printf("[sensor] 0x%02X ACK, chip ID=0x%02X type=%s\n", addr, chipId_, sensorTypeName(type_));
        if (type_ == SensorType::None) { error_ = "Unsupported sensor chip ID"; continue; }
        bool initialized = false;
        if (type_ == SensorType::Bme280) initialized = bme_.begin(addr, &Wire);
        else if (addr == BMP085_I2CADDR) {
            // AC4/5/6 cannot be zero/erased: prevents division by zero on bad calibration reads.
            bool calibrationOK = true;
            for (uint8_t reg : {0xb0, 0xb2, 0xb4}) {
                uint8_t high = 0, low = 0;
                if (!readRegister(addr, reg, high) || !readRegister(addr, reg + 1, low) ||
                    (high == 0 && low == 0) || (high == 0xff && low == 0xff)) calibrationOK = false;
            }
            if (calibrationOK) initialized = bmp_.begin(BMP085_ULTRALOWPOWER, &Wire);
        }
        if (initialized) {
            address_ = addr;
            error_ = "";
            break;
        }
        error_ = "Sensor initialization failed";
    }
    if (address_ && type_ == SensorType::Bme280) bme_.setSampling(Adafruit_BME280::MODE_FORCED,
        Adafruit_BME280::SAMPLING_X1, Adafruit_BME280::SAMPLING_X1,
        Adafruit_BME280::SAMPLING_X1, Adafruit_BME280::FILTER_OFF);
}
Reading Sensor::measure() {
    if (!address_) begin();
    Reading r;
    r.address = detectedAddress_;
    r.chipId = chipId_;
    r.type = type_;
    r.humidityAvailable = type_ == SensorType::Bme280 || type_ == SensorType::Sht40;
    r.error = error_;
    if (!address_) return r;
    if (type_ == SensorType::Sht40) {
        uint8_t data[6];
        if (!readSht(address_, 0xfd, 10, data)) {
            address_ = 0;
            r.error = "SHT40 read or CRC failed";
            return r;
        }
        r.temperature = -45.0f + 175.0f * ((data[0] << 8) | data[1]) / 65535.0f;
        r.humidity = constrain(-6.0f + 125.0f * ((data[3] << 8) | data[4]) / 65535.0f, 0.0f, 100.0f);
        r.valid = r.temperature >= -40.0f && r.temperature <= 125.0f;
        if (!r.valid) r.error = "Invalid SHT40 temperature";
        return r;
    }
    uint8_t id = 0;
    if (!readRegister(address_, 0xd0, id) || id != chipId_) {
        address_ = 0;
        r.error = "Sensor disconnected";
        return r;
    }
    if (type_ == SensorType::Bme280) {
        if (!bme_.takeForcedMeasurement()) {
            address_ = 0;
            r.error = "Measurement timed out";
            return r;
        }
        delay(12);
        r.temperature = bme_.readTemperature();
        r.humidity = bme_.readHumidity();
        r.pressure = bme_.readPressure();
    } else {
        r.temperature = bmp_.readTemperature();
        r.pressure = bmp_.readPressure();
    }
    r.valid = isfinite(r.temperature) && isfinite(r.pressure) &&
        r.temperature >= -40 && r.temperature <= 85 &&
        (!r.humidityAvailable || (isfinite(r.humidity) && r.humidity >= 0 && r.humidity <= 100)) &&
        r.pressure >= 30000 && r.pressure <= 110000;
    if (!r.valid) {
        Serial.printf("[BME] invalid T=%f RH=%f P=%f\n", r.temperature, r.humidity, r.pressure);
        address_ = 0;
        r.error = "Invalid sensor values";
    } else r.error = "";
    return r;
}
void Sensor::diagnose() {
    Serial.println("[I2C] diagnostic: configured pins, then reversed data wires; no filesystem changes");
    lineFault_ = false;
    type_ = SensorType::None;
    address_ = detectedAddress_ = chipId_ = 0;
    for (int swap = 0; swap < 2; ++swap) {
        Wire.end();
        int sda = swap ? PIN_I2C_SCL : PIN_I2C_SDA;
        int scl = swap ? PIN_I2C_SDA : PIN_I2C_SCL;
        if (!softwareProbe(sda, scl, error_)) { lineFault_ = true; return; }
        for (uint32_t hz : {100000UL, 10000UL}) {
            Wire.end();
            Wire.begin(sda, scl, hz);
            Wire.setTimeOut(15);
            Serial.printf("[I2C] SDA=%d SCL=%d clock=%lu levels=%d/%d\n", sda, scl,
                static_cast<unsigned long>(hz), digitalRead(sda), digitalRead(scl));
            unsigned found = 0, errors = 0;
            for (uint8_t addr = 8; addr < 120; ++addr) {
                Wire.beginTransmission(addr);
                uint8_t result = Wire.endTransmission();
                if (result == 0) {
                    ++found;
                    if (addr >= 0x44 && addr <= 0x46) {
                        uint8_t serial[6];
                        Serial.printf("[I2C] ACK 0x%02X SHT4x serial CRC=%s\n", addr,
                            readSht(addr, 0x89, 2, serial) ? "ok" : "failed");
                        continue;
                    }
                    uint8_t id = 0;
                    bool read = readRegister(addr, 0xd0, id);
                    Serial.printf("[I2C] ACK 0x%02X chipID_read=%s chipID=0x%02X\n", addr, read ? "ok" : "failed", id);
                } else if (result != 2) {
                    if (++errors >= 4) { Serial.println("[I2C] scan stopped after repeated bus errors"); break; }
                }
                delay(1);
            }
            Serial.printf("[I2C] found=%u bus_errors=%u\n", found, errors);
        }
    }
    Wire.end();
    begin();
    Serial.println("[I2C] configured pins restored; diagnostic complete");
}
