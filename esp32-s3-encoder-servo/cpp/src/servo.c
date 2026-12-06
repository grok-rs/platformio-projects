#include <stdbool.h>
#include <stdio.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Мініпроєкт модуля 3, завдання 1 «Керування сервоприводом».
// Клацання енкодера повертає вал на крок у той самий бік. Коротке натискання кнопки ділить крок
// навпіл: 8° → 4° → 2° → 1° → знову 8°. Довге (0,8 с) — вал у центр, 90°.
// На краю (0° або 180°) спроба крутити далі — короткий писк зумера.
#define ENC_CLK     5     // KY-040: CLK = A, DT = B, SW — кнопка на GND
#define ENC_DT      6
#define ENC_SW      7
#define SERVO_PIN   14
#define BUZZER_PIN  15    // пасивний зумер: йому потрібна частота, а не просто HIGH

#define SERVO_HZ    50
#define PERIOD_US   (1000000 / SERVO_HZ)
#define DUTY_BITS   14
#define MIN_US      500   // 0°   (калібрування: якщо на краю серво дзижчить — звузьте)
#define MAX_US      2500  // 180°

#define STEP_MAX    8     // крок на клацання, градусів; після 1° знову 8°
#define LONG_MS     800   // утримання довше — центр
#define DEBOUNCE_MS 20    // кнопка має бути стабільною стільки мс
#define BEEP_HZ     2000
#define BEEP_MS     60

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

// Квадратурний декодер за таблицею переходів (урок 3.6): індекс = (старий стан << 2) | новий.
// +1 і −1 — дозволені кроки, 0 — «не змінився» або неможливий стрибок (брязкіт, пропуск).
// Клацання KY-040 — це повний цикл з 4 переходів, тож крок віддаємо лише в стані спокою 11.
static int encoder_step(void) {
    static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    static int last = 3, acc = 0;
    int now = (gpio_get_level(ENC_CLK) << 1) | gpio_get_level(ENC_DT);
    if (now == last) return 0;
    acc += table[(last << 2) | now];
    last = now;
    if (now != 3) return 0;
    int step = acc >= 2 ? 1 : acc <= -2 ? -1 : 0;  // ±4 — чисте клацання, ±2..3 — з пропусками
    acc = 0;
    return step;
}

// Кнопка: 1 — коротке натискання (на відпусканні), 2 — довге (поки ще тримають), 0 — нічого.
static int button_event(void) {
    static int stable = 1, count = 0;
    static int64_t down_at = 0;
    static bool long_done = false;
    int raw = gpio_get_level(ENC_SW);
    if (raw == stable) {
        count = 0;
    } else if (++count >= DEBOUNCE_MS) {  // викликаємо раз на 1 мс, тож лічильник = мілісекунди
        stable = raw;
        count = 0;
        if (stable == 0) {
            down_at = now_ms();
            long_done = false;
        } else if (!long_done) {
            return 1;
        }
    }
    if (stable == 0 && !long_done && now_ms() - down_at >= LONG_MS) {
        long_done = true;
        return 2;
    }
    return 0;
}

static void servo_write(int deg) {
    int us = MIN_US + deg * (MAX_US - MIN_US) / 180;
    uint32_t duty = (uint32_t)us * (1 << DUTY_BITS) / PERIOD_US;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}

// Зумер на окремому таймері LEDC: частота = висота тону, заповнення 50 % = звук, 0 = тиша.
static void tone(int hz) {
    if (hz > 0) ESP_ERROR_CHECK(ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, hz));
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, hz > 0 ? 512 : 0));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
}

static void hw_init(void) {
    gpio_config_t in = {
        .pin_bit_mask = (1ULL << ENC_CLK) | (1ULL << ENC_DT) | (1ULL << ENC_SW),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};  // на SW модуль підтяжки не має
    ESP_ERROR_CHECK(gpio_config(&in));

    ledc_timer_config_t t0 = {.speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
                              .duty_resolution = DUTY_BITS, .freq_hz = SERVO_HZ, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t0));
    ledc_channel_config_t c0 = {.speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
                                .timer_sel = LEDC_TIMER_0, .gpio_num = SERVO_PIN, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&c0));

    ledc_timer_config_t t1 = {.speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1,
                              .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = BEEP_HZ, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t1));
    ledc_channel_config_t c1 = {.speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_1,
                                .timer_sel = LEDC_TIMER_1, .gpio_num = BUZZER_PIN, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&c1));
}

void app_main(void) {
    hw_init();
    int angle = 90, step = STEP_MAX;
    int64_t beep_end = 0;
    servo_write(angle);
    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("Серво з енкодером: клацання = крок, кнопка = крок навпіл (8-4-2-1), довго = центр\n");
    printf("Кут  90°, крок 8°\n");

    while (1) {
        int dir = encoder_step();
        if (dir != 0) {
            int next = angle + dir * step;
            if (next < 0) next = 0;
            if (next > 180) next = 180;
            if (next == angle) {  // уже на краю, а крутять далі
                tone(BEEP_HZ);
                beep_end = now_ms() + BEEP_MS;
                printf("Край %d°: далі не можна\n", angle);
            } else {
                angle = next;
                servo_write(angle);
                printf("Кут %3d°, крок %d°\n", angle, step);
            }
        }

        int btn = button_event();
        if (btn == 1) {
            step = step > 1 ? step / 2 : STEP_MAX;
            printf("Крок %d°\n", step);
        } else if (btn == 2) {
            angle = 90;
            servo_write(angle);
            printf("Центр: кут  90°\n");
        }

        if (beep_end != 0 && now_ms() >= beep_end) {  // писк вимикаємо без delay: енкодер не чекає
            tone(0);
            beep_end = 0;
        }
        vTaskDelay(1);  // опитування раз на 1 мс (FREERTOS_HZ = 1000)
    }
}
