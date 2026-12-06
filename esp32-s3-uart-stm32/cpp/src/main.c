#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Модуль 4, урок 4.1, ДЗ: дві плати, один UART.
// Кнопка на ESP32-S3 → байт 'T' → STM32 перемикає свій LED (PC13).
// Кнопка KEY на STM32 → байт 'T' → ESP32-S3 перемикає свій LED (GPIO15).
#define LED         GPIO_NUM_15  // через 220 Ом на GND
#define BTN         GPIO_NUM_21  // кнопка на GND, внутрішня підтяжка: натиснута = 0
#define LINK        UART_NUM_1   // UART0 — це GPIO43/44 (роз'єм «COM»), консоль у нас іде через USB
#define LINK_TX     GPIO_NUM_17  // → PA3 (USART2_RX) Black Pill
#define LINK_RX     GPIO_NUM_18  // ← PA2 (USART2_TX) Black Pill
#define BAUD        9600         // спершу 9600; потім 115200 — на ОБОХ платах однаково
#define CMD_TOGGLE  'T'          // протокол: один байт, «перемкни світлодіод»
#define DEBOUNCE_MS 30           // рівень кнопки має протриматися 30 мс

static void link_init(void) {
    uart_config_t cfg = {
        .baud_rate = BAUD,
        .data_bits = UART_DATA_8_BITS,  // 8N1: 8 біт даних, без парності, 1 стоп-біт
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,  // лише TX, RX і GND: без RTS/CTS
        .source_clk = UART_SCLK_DEFAULT,
    };
    // Кільцевий буфер RX 256 Б у RAM (більший за апаратне FIFO 128 Б); TX без буфера: write чекає, поки байт піде у FIFO
    ESP_ERROR_CHECK(uart_driver_install(LINK, 256, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(LINK, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(LINK, LINK_TX, LINK_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

void app_main(void) {
    gpio_config_t led = {.pin_bit_mask = 1ULL << LED, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&led);
    gpio_config_t btn = {.pin_bit_mask = 1ULL << BTN, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&btn);
    link_init();

    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("UART1 %d 8N1: TX GPIO17 -> PA3, RX GPIO18 <- PA2. Кнопка GPIO21, LED GPIO15\n", BAUD);

    bool led_on = false;
    int last_read = 1, stable = 1;  // відпущена кнопка = 1
    TickType_t last_change = 0;
    int presses = 0;
    while (1) {
        // 1) Прийом: чекаємо байт до 10 мс. Це заодно й темп циклу — окремий vTaskDelay не потрібен.
        uint8_t rx;
        if (uart_read_bytes(LINK, &rx, 1, pdMS_TO_TICKS(10)) == 1) {
            if (rx == CMD_TOGGLE) {
                led_on = !led_on;
                gpio_set_level(LED, led_on);
                printf("RX 'T' (0x54) від STM32 -> LED %s\n", led_on ? "ON" : "OFF");
            } else if (rx != '\r' && rx != '\n') {
                printf("RX 0x%02X — невідома команда, пропускаю\n", rx);  // сміття = часто різна швидкість
            }
        }

        // 2) Кнопка: новий рівень приймаємо, коли він не змінювався DEBOUNCE_MS
        int r = gpio_get_level(BTN);
        TickType_t now = xTaskGetTickCount();
        if (r != last_read) {
            last_read = r;
            last_change = now;  // відскок — відлік заново
        }
        if (now - last_change >= pdMS_TO_TICKS(DEBOUNCE_MS) && r != stable) {
            stable = r;
            if (stable == 0) {  // натиснули
                uint8_t cmd = CMD_TOGGLE;
                uart_write_bytes(LINK, &cmd, 1);
                printf("BTN #%d -> TX 'T' (0x54) на STM32\n", ++presses);
            }
        }
    }
}
