#pragma once
#ifndef LOGGER_BOARD_S3
#define LOGGER_BOARD_S3 0
#endif

#if LOGGER_BOARD_S3
#define LOGGER_BOARD_FAMILY "S3"
constexpr int PIN_TFT_BL = 38;
constexpr int PIN_BTN_RIGHT = 14;
constexpr int PIN_BTN_LEFT = 0;
// The physical 4-pin JST connector routes U0TXD/U0RXD in the schematic.
// The separate 18/17 I2C bus is routed to the pin header and LCD touch.
constexpr int PIN_I2C_SDA = 43;
constexpr int PIN_I2C_SCL = 44;
constexpr int PIN_BAT_ADC = 4;
constexpr int PIN_ADC_ENABLE = 15; // Peripheral power on battery.
#else
#define LOGGER_BOARD_FAMILY "ORIGINAL"
// Original ESP32 T-Display. Silkscreen labels: 3V, G, 21, 22, 33.
constexpr int PIN_TFT_BL = 4;
constexpr int PIN_BTN_RIGHT = 35; // external board pull-up, active LOW
constexpr int PIN_BTN_LEFT = 0;   // boot strap; used only after boot
constexpr int PIN_I2C_SDA = 21;
constexpr int PIN_I2C_SCL = 22;
constexpr int PIN_BAT_ADC = 34;
constexpr int PIN_ADC_ENABLE = 14;
#define USB_SENSE_GPIO 33
constexpr int PIN_USB_SENSE = USB_SENSE_GPIO; // actual USB VBUS -> 100k -> 33 -> 100k -> G
#endif
