#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Мініпроєкт модуля 3, завдання 2 «Сейф».
// Крутите в один бік — поточна цифра росте 0 → 9 → 0. Перше клацання в інший бік підтверджує
// цифру і починає наступну з 0 (як на кодовому замку з диском). Після останньої цифри зміна
// напрямку перевіряє код. Кнопка — скинути набране (це теж спроба). Три спроби — тривога і блок
// до перезавантаження. Вірний код — мелодія, замок-серво відчиняється, реле вмикається.
#define ENC_CLK     5
#define ENC_DT      6
#define ENC_SW      7
#define RELAY_PIN   2     // HIGH → BC547 відкритий → модуль реле (active-LOW) увімкнений
#define SERVO_PIN   14
#define BUZZER_PIN  15

#define SECRET      "2580"               // код сейфа: від 1 до 8 цифр
#define PIN_LEN     (sizeof(SECRET) - 1)
#define MAX_TRIES   3
#define LOCK_DEG    0     // ригель засунутий
#define OPEN_DEG    90    // ригель відсунутий
#define DEBOUNCE_MS 20

_Static_assert(PIN_LEN >= 1 && PIN_LEN <= 8, "PIN: від 1 до 8 цифр");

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

static int button_pressed(void) {  // 1 — щойно натиснули (рівень 0 тримається DEBOUNCE_MS)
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

static void servo_write(int deg) {  // 50 Гц, 14 біт: 500..2500 мкс = 0..180°
    uint32_t us = 500 + deg * 2000 / 180;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, us * (1 << 14) / 20000));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}

static void tone(int hz) {
    if (hz > 0) ESP_ERROR_CHECK(ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, hz));
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, hz > 0 ? 512 : 0));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
}

// Мелодія блокує цикл — під час неї вводити все одно нічого.
static void play(const int *hz, int n, int ms) {
    for (int k = 0; k < n; k++) {
        tone(hz[k]);
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
    tone(0);
}

static void hw_init(void) {
    gpio_config_t in = {.pin_bit_mask = (1ULL << ENC_CLK) | (1ULL << ENC_DT) | (1ULL << ENC_SW),
                        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&in));
    gpio_config_t out = {.pin_bit_mask = 1ULL << RELAY_PIN, .mode = GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&out));
    gpio_set_level(RELAY_PIN, 0);

    ledc_timer_config_t t0 = {.speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
                              .duty_resolution = LEDC_TIMER_14_BIT, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t0));
    ledc_channel_config_t c0 = {.speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
                                .timer_sel = LEDC_TIMER_0, .gpio_num = SERVO_PIN, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&c0));
    ledc_timer_config_t t1 = {.speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1,
                              .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t1));
    ledc_channel_config_t c1 = {.speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_1,
                                .timer_sel = LEDC_TIMER_1, .gpio_num = BUZZER_PIN, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&c1));
}

static int tries = 0;     // використані спроби
static int pos = 0;       // скільки цифр уже почато (0 — спроба ще не почалася)
static int dir = 0;       // напрямок поточної цифри: +1 або −1
static char code[8];      // набрані цифри

static void prompt(void) {
    pos = 0;
    printf("Спроба %d/%d: ", tries + 1, MAX_TRIES);
    fflush(stdout);  // рядок без '\n' інакше сидить у буфері
}

// Спробу витрачено (невірний код або скидання). Після третьої — тривога і блок.
static void attempt_failed(const char *why) {
    tries++;
    printf(" — %s\n", why);
    if (tries < MAX_TRIES) {
        prompt();
        return;
    }
    printf("Спроби вичерпано. ТРИВОГА! Блок до перезавантаження (кнопка RST)\n");
    static const int siren[] = {880, 660, 880, 660, 880, 660, 880, 660};
    for (int k = 0; k < 3; k++) play(siren, 8, 250);
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));  // нічого не реагує; живий лише RST
}

static void on_tick(int d) {
    if (pos == 0 || d != dir) {          // перше клацання спроби або зміна напрямку
        if (pos == PIN_LEN) {            // останню цифру підтверджено → перевірка
            if (memcmp(code, SECRET, PIN_LEN) == 0) {
                static const int ok[] = {523, 659, 784, 1047};  // До-Мі-Соль-До
                printf(" — ВІДЧИНЕНО\n");
                play(ok, 4, 150);
                servo_write(OPEN_DEG);
                gpio_set_level(RELAY_PIN, 1);
                printf("Замок %d°, реле увімкнене. Кнопка — зачинити\n", OPEN_DEG);
                pos = -1;                // відчинено: енкодер ігноруємо до кнопки
            } else {
                attempt_failed("невірно");
            }
            return;
        }
        dir = d;
        code[pos++] = '0';               // нова цифра починається з 0
        printf("0");
    } else {
        char *c = &code[pos - 1];
        *c = *c == '9' ? '0' : *c + 1;   // 9 → 0 по колу
        printf("\b%c", *c);              // \b — курсор на символ назад, нова цифра поверх старої
    }
    fflush(stdout);
}

void app_main(void) {
    hw_init();
    servo_write(LOCK_DEG);
    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("Сейф: PIN з %d цифр. Крутіть — цифра росте, інший бік — наступна цифра, кнопка — скинути\n",
           (int)PIN_LEN);
    prompt();

    while (1) {
        int d = encoder_step();
        if (d != 0 && pos >= 0) on_tick(d);
        if (button_pressed()) {
            if (pos < 0) {               // було відчинено → зачиняємо, лічильник спроб з нуля
                servo_write(LOCK_DEG);
                gpio_set_level(RELAY_PIN, 0);
                tries = 0;
                printf("Зачинено\n");
                prompt();
            } else if (pos > 0) {        // скидання — теж спроба; порожню спробу не рахуємо
                attempt_failed("скинуто");
            }
        }
        vTaskDelay(1);
    }
}
