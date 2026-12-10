#include <Arduino.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <math.h>
#include "config.h"
#include "pins.h"
#include "settings.h"
#include "clock_state.h"
#include "storage.h"
#include "sensor.h"
#include "power.h"
#include "display.h"
#include "service.h"
#include "network.h"
#include <esp_system.h>
#include "ota_guard.h"

namespace {
Settings settings;
ClockState clockState;
Storage storage;
Sensor sensor;
Power power;
Display display;
OtaGuard ota;
Reading reading;
Service service(settings, clockState, storage, power, ota, reading);
float battery = NAN;
bool settingsOK = false;
uint32_t lastActivity = 0, lastLive = 0, lastServiceDraw = 0;
uint32_t appliedInterval = DEFAULT_INTERVAL_S;
enum class View { Values, Graph, Device, Service };
View view = View::Values;

void exportSerialHistory() {
    // ACK each group so a slow browser cannot overflow the USB CDC buffer.
    constexpr unsigned batchSize = 8;
    const uint32_t started = millis();
    unsigned long count = 0;
    uint16_t checksum = 0xffff;
    auto active = [&]() {
        return millis() - started < 360000UL && (!LOGGER_BOARD_S3 || power.external());
    };
    if (!storage.ready()) { Serial.println("TDH/1 ERROR storage"); return; }
    Serial.printf("TDH/1 BEGIN %s %012llx\r\n", LOGGER_BOARD_FAMILY,
        static_cast<unsigned long long>(ESP.getEfuseMac()));
    Serial.print(logger::CSV_HEADER);
    const bool complete = storage.visit([&](const logger::Record &record) {
        power.poll();
        if (!active()) return false;
        char row[160];
        const int length = logger::formatCsvRow(record, row, sizeof(row));
        if (length <= 0 || length >= static_cast<int>(sizeof(row))) return false;
        const auto *bytes = reinterpret_cast<const uint8_t *>(row);
        if (Serial.write(bytes, length) != static_cast<size_t>(length)) return false;
        checksum = logger::crc16(bytes, length, checksum);
        if (++count % batchSize != 0) return true;
        const uint32_t waitStarted = millis();
        while (active() && millis() - waitStarted < 3000) {
            power.poll();
            if (Serial.available()) return Serial.read() == '+';
            delay(1);
        }
        return false;
    });
    if (complete) Serial.printf("TDH/1 END %lu %04x\r\n", count, checksum);
    else Serial.println("TDH/1 ERROR incomplete");
    // A disconnected S3 can lose USB during this synchronous snapshot.
    if (!power.external() && service.running()) service.stop();
}

class Button {
public:
    explicit Button(int pin) : pin_(pin) {}
    void begin() { stable_ = candidate_ = digitalRead(pin_) == LOW; changed_ = millis(); }
    bool pressed() {
        const bool next = digitalRead(pin_) == LOW;
        if (next != candidate_) { candidate_ = next; changed_ = millis(); }
        if (candidate_ != stable_ && millis() - changed_ >= 35) {
            stable_ = candidate_;
            return stable_;
        }
        return false;
    }
private:
    int pin_;
    bool stable_ = false, candidate_ = false;
    uint32_t changed_ = 0;
};
Button right(PIN_BTN_RIGHT), left(PIN_BTN_LEFT);

void render() {
    if (!display.awake()) return;
    switch (view) {
    case View::Graph: display.graph(storage, clockState, reading.type == SensorType::Bmp085180); break;
    case View::Device: display.device(clockState, storage, settings.intervalS, power.external()); break;
    case View::Service:
        if (service.running()) display.service(service.network(), service.ip(), settings.adminPassword, settings.authEnabled);
        else display.message("Service unavailable", LOGGER_BOARD_S3 ? "Connect to USB host" :
            USB_SENSE_WIRED ? "Connect USB power" : "USB sense not fitted");
        break;
    default: display.values(reading, battery, power.external(), storage, clockState.session()); break;
    }
}
void sampleDue() {
    if (service.updating() || ota.trial()) return; // no v2 writes until OTA health is confirmed
    if (settings.intervalS != appliedInterval) {
        appliedInterval = settings.intervalS;
        clockState.setDeadline(clockState.nowUs() + static_cast<uint64_t>(appliedInterval) * 1000000ULL);
    }
    const uint64_t now = clockState.nowUs();
    if (clockState.deadline() && now < clockState.deadline()) return;
    battery = power.batteryVoltage();
    const bool lowBattery = !power.external() && isfinite(battery) && battery < LOW_BATTERY_V;
    if (!lowBattery) {
        reading = sensor.measure();
        logger::Record r{};
        r.session = clockState.session();
        r.elapsedS = clockState.elapsedS();
        r.epoch = clockState.epoch();
        r.flags = logger::typeFlags(reading.type);
        r.humidity = logger::HUMIDITY_UNAVAILABLE;
        if (r.epoch) r.flags |= logger::FLAG_UTC;
        if (reading.valid) {
            r.flags |= logger::FLAG_SENSOR_OK;
            r.temperature = lroundf(reading.temperature * 100);
            if (reading.humidityAvailable) {
                r.flags |= logger::FLAG_HUMIDITY;
                r.humidity = lroundf(reading.humidity * 100);
            }
            if (isfinite(reading.pressure)) r.pressure = lroundf(reading.pressure);
        }
        const bool saved = storage.append(r);
        Serial.printf("sample session=%lu elapsed=%lu sensor=%s log=%s type=%s T=%.2f C P=%.1f Pa RH=%s\n",
            static_cast<unsigned long>(r.session), static_cast<unsigned long>(r.elapsedS),
            reading.valid ? "ok" : "missing", saved ? "ok" : "error", sensorTypeName(reading.type),
            reading.temperature, reading.pressure,
            reading.valid && reading.humidityAvailable ? String(reading.humidity, 2).c_str() : "NA");
    } else reading.valid = false;
    const uint32_t interval = lowBattery ? LOW_BATTERY_RECHECK_S : settings.intervalS;
    const uint64_t previous = clockState.deadline() ? clockState.deadline() : now;
    clockState.setDeadline(logger::advanceDeadline(previous, clockState.nowUs(), interval));
    lastLive = millis();
    render();
}
void wakeUI(View next, bool fresh) {
    lastActivity = millis();
    view = next;
    if (!display.awake()) display.wake(settings.brightness);
    if (fresh && !service.updating()) {
        battery = power.batteryVoltage();
        reading = sensor.measure();
        lastLive = millis();
    }
    render();
}
void sleepNow() {
    display.sleep();
    // Right button has a physical pull-up. GPIO35 has no internal pull-up.
    rtc_gpio_deinit(static_cast<gpio_num_t>(PIN_BTN_RIGHT));
    uint64_t now = clockState.nowUs();
    uint64_t duration = clockState.deadline() > now ? clockState.deadline() - now : 1000;
    // A held/stuck button must not create an immediate wake loop or keep CPU on.
    if (digitalRead(PIN_BTN_RIGHT) == HIGH)
        esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(PIN_BTN_RIGHT), 0);
    else duration = std::min<uint64_t>(duration, 5000000ULL);
    esp_sleep_enable_timer_wakeup(std::max<uint64_t>(duration, 1000));
    rtc_gpio_init(static_cast<gpio_num_t>(PIN_ADC_ENABLE));
    rtc_gpio_set_direction(static_cast<gpio_num_t>(PIN_ADC_ENABLE), RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_set_level(static_cast<gpio_num_t>(PIN_ADC_ENABLE), LOGGER_BOARD_S3 ? 0 : 1);
    rtc_gpio_hold_en(static_cast<gpio_num_t>(PIN_ADC_ENABLE));
#if LOGGER_BOARD_S3
    // GPIO38 is not an RTC pin. The S3 peripheral supply is also off in sleep.
    gpio_hold_en(static_cast<gpio_num_t>(PIN_TFT_BL));
    gpio_deep_sleep_hold_en();
#else
    rtc_gpio_init(static_cast<gpio_num_t>(PIN_TFT_BL));
    rtc_gpio_set_direction(static_cast<gpio_num_t>(PIN_TFT_BL), RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_set_level(static_cast<gpio_num_t>(PIN_TFT_BL), 0);
    rtc_gpio_hold_en(static_cast<gpio_num_t>(PIN_TFT_BL));
#endif
    Serial.flush();
    clockState.prepareSleep();
    esp_deep_sleep_start();
}
}
void setup() {
#if LOGGER_BOARD_S3
    Serial.setTxBufferSize(2048); // One complete USB history batch plus framing.
#endif
    Serial.begin(115200);
#if LOGGER_BOARD_S3
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_TFT_BL));
    gpio_deep_sleep_hold_dis();
#else
    // Keep display dark on every timer boot, before any library initialization.
    rtc_gpio_hold_dis(static_cast<gpio_num_t>(PIN_TFT_BL));
    rtc_gpio_deinit(static_cast<gpio_num_t>(PIN_TFT_BL));
#endif
    pinMode(PIN_TFT_BL, OUTPUT);
    digitalWrite(PIN_TFT_BL, LOW);
    ota.begin();
    clockState.begin();
    power.begin();
    rtc_gpio_deinit(static_cast<gpio_num_t>(PIN_BTN_RIGHT));
    pinMode(PIN_BTN_RIGHT, INPUT);
    pinMode(PIN_BTN_LEFT, INPUT_PULLUP);
    right.begin(); left.begin();
    settingsOK = loadSettings(settings);
    appliedInterval = settings.intervalS;
    storage.begin();
    sensor.begin();
    service.setTick(sampleDue);
    if (settingsOK && !power.external() && clockState.newSession() && settings.autoTime &&
        !ota.trial() && esp_reset_reason() != ESP_RST_BROWNOUT) {
        display.wake(settings.brightness);
        display.message("Time synchronization", "Wi-Fi / NTP: max 83 s");
        const auto result = syncBatteryTime(settings, clockState, power);
        Serial.printf("[time] Battery startup: %s\n", batteryTimeResultName(result));
    }
    if (power.external() && settingsOK) service.begin();
    sampleDue();
    const auto cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_UNDEFINED || cause == ESP_SLEEP_WAKEUP_EXT0 || power.external())
        wakeUI(power.external() ? View::Service : View::Values, !reading.valid);
    if (!settingsOK) {
        if (!display.awake()) display.wake(settings.brightness);
        display.message("Settings ERROR", "Inspect serial / NVS backup");
    }
    Serial.printf("T-Display %s usb_sense=%d bench=%d history=%s settings=%s board=%s\n", FW_VERSION,
        USB_SENSE_WIRED, FORCE_SERVICE_MODE, storage.ready() ? "ok" : storage.error().c_str(),
        settingsOK ? "ok" : "error", LOGGER_BOARD_FAMILY);
}
void loop() {
    if (Serial.available() && !service.updating() && !ota.trial()) {
        const char command = Serial.read();
        if (command == 'i') {
            sensor.diagnose();
            reading = sensor.measure();
            render();
        } else if (command == 'n') {
            Serial.printf("[network] external=%d running=%d slot=%d status=%d ip=%s\n", power.external(),
                service.running(), service.wifiIndex()+1, static_cast<int>(WiFi.status()), WiFi.localIP().toString().c_str());
        } else if (command == 'x') {
            exportSerialHistory();
        } else if (command == 'v') {
            logger::Record latest;
            if (storage.latest(latest)) {
                char row[160];
                logger::formatCsvRow(latest, row, sizeof(row));
                Serial.print(logger::CSV_HEADER); Serial.print(row);
            } else Serial.println("No history record");
        }
    }
    if (power.poll()) {
        if (power.external() && settingsOK) {
            service.begin();
            wakeUI(View::Service, true);
        } else if (!service.updating()) {
            service.stop();
            if (display.awake()) wakeUI(View::Values, true);
        }
    }
    service.poll();
    if (!power.external() && service.running() && !service.updating()) service.stop();
    sampleDue();
    if (right.pressed()) {
        if (!display.awake() || view == View::Service || view == View::Device) wakeUI(View::Values, true);
        else wakeUI(view == View::Values ? View::Graph : View::Values, view == View::Graph);
    }
    if (left.pressed()) wakeUI(view == View::Device ? View::Service : View::Device, false);
    if (display.awake() && !service.updating()) {
        if (view == View::Values && millis() - lastLive >= 5000) {
            reading = sensor.measure();
            lastLive = millis();
            render();
        }
        if ((view == View::Service || view == View::Device) && millis() - lastServiceDraw > 1000) {
            lastServiceDraw = millis(); render();
        }
        if (millis() - lastActivity >= settings.screenTimeoutS * 1000UL) display.sleep();
    }
    if (ota.trial() && settingsOK && storage.ready() && (power.external() ? service.available() : millis() > 1000))
        ota.confirm();
    // An unconfirmed trial stays awake; its watchdog forces a rollback reboot.
    if (!display.awake() && !power.external() && !service.updating() && !ota.trial()) sleepNow();
    delay(5);
}
