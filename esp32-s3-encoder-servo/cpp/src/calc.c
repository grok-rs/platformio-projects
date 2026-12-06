#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Мініпроєкт модуля 3, завдання 3 «Калькулятор».
// Енкодер — перше число, кнопка; енкодер — дія (+ - × ÷), кнопка; енкодер — друге число, кнопка.
// Рядок у консолі росте на місці: 234 → 234 + → 234 + 77 → 234 + 77 = 311. Змінене поле
// стираємо символами '\b' і друкуємо заново.
#define ENC_CLK     5
#define ENC_DT      6
#define ENC_SW      7
#define DEBOUNCE_MS 20
#define MAX_NUM     9999  // числа 0..9999
#define FAST_MS     40    // клацання частіше за 40 мс — крок 10 замість 1

static int encoder_step(void) {  // таблиця переходів, крок лише у стані спокою 11 (див. servo.c)
    static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    static int last = 3, acc = 0;
    int now = (gpio_get_level(ENC_CLK) << 1) | gpio_get_level(ENC_DT);
    if (now == last) return 0;
    acc += table[(last << 2) | now];
    last = now;
    if (now != 3) return 0;
    int step = acc >= 2 ? 1 : acc <= -2 ? -1 : 0;
    acc = 0;
    return step;
}

static int button_pressed(void) {
    static int stable = 1, count = 0;
    int raw = gpio_get_level(ENC_SW);
    if (raw == stable) {
        count = 0;
        return 0;
    }
    if (++count < DEBOUNCE_MS) return 0;
    stable = raw;
    count = 0;
    return stable == 0;
}

// Поле дії — знак і пробіл після нього. × і ÷ — два байти UTF-8, але одна клітинка екрана.
static const char *OPS[] = {"+ ", "- ", "× ", "÷ "};

// Переписати поле в кінці рядка: shown — скільки клітинок воно займає зараз.
static int redraw(int shown, const char *text, int width) {
    for (int k = 0; k < shown; k++) printf("\b");
    printf("%s", text);
    for (int k = width; k < shown; k++) printf(" ");  // нове поле коротше — затираємо хвіст
    for (int k = width; k < shown; k++) printf("\b");
    fflush(stdout);
    return width;
}

static void show_result(int a, int op, int b) {
    printf(" = ");
    if (op == 0) printf("%d", a + b);
    if (op == 1) printf("%d", a - b);
    if (op == 2) printf("%d", a * b);
    if (op == 3) {
        if (b == 0) printf("помилка: ділення на 0");
        else if (a % b == 0) printf("%d", a / b);
        else {
            int x = (a * 100 + b / 2) / b;  // два знаки після коми, з округленням
            printf("%d.%02d", x / 100, x % 100);
        }
    }
    printf("\n");
}

void app_main(void) {
    gpio_config_t in = {.pin_bit_mask = (1ULL << ENC_CLK) | (1ULL << ENC_DT) | (1ULL << ENC_SW),
                        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&in));
    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("Калькулятор: енкодер — число або дія, кнопка — далі. Швидке обертання — крок 10\n");

    int stage = 0;           // 0 — перше число, 1 — дія, 2 — друге число
    int a = 0, op = 0, b = 0;
    int shown = 0;           // ширина поля, яке зараз редагуємо (0 — ще нічого не надруковано)
    int64_t last_tick = 0;
    char text[8];

    while (1) {
        int d = encoder_step();
        if (d != 0) {
            int64_t now = esp_timer_get_time() / 1000;
            int step = now - last_tick < FAST_MS ? 10 : 1;
            last_tick = now;
            if (stage == 1) {
                op = (op + d + 4) % 4;  // по колу в обидва боки
                shown = redraw(shown, OPS[op], 2);
            } else {
                int *v = stage == 0 ? &a : &b;
                *v += d * step;
                if (*v < 0) *v = 0;
                if (*v > MAX_NUM) *v = MAX_NUM;
                int width = snprintf(text, sizeof text, "%d", *v);
                shown = redraw(shown, text, width);
            }
        }

        if (button_pressed()) {
            if (stage != 1 && shown == 0) redraw(0, "0", 1);  // число ще не крутили — показуємо 0
            if (stage == 0) {
                printf(" ");
                shown = redraw(0, OPS[op], 2);  // «234 + »
                stage = 1;
            } else if (stage == 1) {
                shown = 0;
                stage = 2;
            } else {
                show_result(a, op, b);
                a = b = op = 0;
                shown = 0;
                stage = 0;
            }
        }
        vTaskDelay(1);
    }
}
