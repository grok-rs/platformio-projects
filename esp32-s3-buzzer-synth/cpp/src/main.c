#include <stdio.h>
#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_timer.h"

// Модуль 3, урок 3.4, ДЗ: пасивний зумер на GPIO15 (через ключ BC547).
// Завдання 1: неблокувальний програвач. Звук — ШІМ від LEDC, крок — сталий тік 50 мс від esp_timer.
//             Своєї задачі FreeRTOS і жодного delay немає: app_main усе налаштовує і виходить.
// Завдання 2: синтезатор. Мелодії записані літерами нот, програвач грає їх по черзі, по колу.
#define BUZZER_GPIO 15
#define TICK_MS     50   // крок програвача
#define BEAT_TICKS  6    // одна доля = 6 тіків = 300 мс; останній тік кожної ноти — тиша
#define GAP_TICKS   20   // 1 с тиші перед кожною мелодією
#define DEF_OCTAVE  4    // октава нот без цифри: C = C4 = 262 Гц
#define DUTY_ON     512  // 50 % з 1024 (10 біт): меандр, найгучніше для пасивного зумера

// Запис мелодії: C D E F G A B — нота на одну долю; # після літери — дієз (F#);
// цифра 3…7 — октава (C5); кожен «-» — ще одна доля; _ — пауза; пробіли й | — лише для очей.
static const char *const NAMES[] = {"Baby Shark", "Jingle Bells", "We Will Rock You", "Twinkle Twinkle",
                                    "Twinkle (спрощено)", "Old MacDonald", "Old MacDonald (спрощено)"};
static const char *const SONGS[] = {
    "C D E- | C D E- | C D E--",
    "E E E- | E E E- | E G C D | E---",
    "C C D_ | C C D_ | C C D E-",
    "C C G G | A A G- | F F E E | D D C-",
    "C C D D | E E D-",
    "G G G D | E E D- | B B A A | G---",
    "C C C D | E E D-",
};
#define N_SONGS 7

// Частоти 4-ї октави, Гц: C C# D D# E F F# G G# A A# B. Сусідні відрізняються в 2^(1/12) ≈ 1,0595 раза.
static const int NOTE4[12] = {262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494};
static const int SEMI[7] = {9, 11, 0, 2, 4, 5, 7};  // півтонів від C для літер A B C D E F G

static int song = -1;         // номер мелодії, що грає
static const char *pos = "";  // наступний символ запису
static int left = 40;         // тіків до наступної події; перші 2 с тиші — монітор встигає під'єднатися

static void buzzer(int hz) {  // 0 — тиша
    if (hz > 0) ESP_ERROR_CHECK(ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, hz));
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, hz > 0 ? DUTY_ON : 0));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}

// Кожні TICK_MS з задачі esp_timer. Нічого не чекає: або рахує тік, або бере наступну ноту.
static void on_tick(void *arg) {
    if (--left > 0) {
        if (left == 1) buzzer(0);  // останній тік — тиша: «C C» звучить як дві ноти, а не одна довга
        return;
    }
    while (1) {
        char c = *pos;
        if (c == 0) {  // мелодія скінчилась: беремо наступну і мовчимо GAP_TICKS
            song = (song + 1) % N_SONGS;
            pos = SONGS[song];
            printf("\n== %d/%d %s: %s\n", song + 1, N_SONGS, NAMES[song], pos);
            left = GAP_TICKS;
            return;
        }
        pos++;
        if (c != '_' && (c < 'A' || c > 'G')) continue;  // пробіл, | і незнайомі символи пропускаємо

        int sharp = 0, oct = DEF_OCTAVE, beats = 1;
        if (c != '_' && *pos == '#') { sharp = 1; pos++; }
        if (c != '_' && *pos >= '3' && *pos <= '7') oct = *pos++ - '0';
        while (*pos == '-') { beats++; pos++; }
        left = beats * BEAT_TICKS;

        if (c == '_') {
            buzzer(0);
            printf("  пауза         ×%d\n", beats);
        } else {
            int n = oct * 12 + SEMI[c - 'A'] + sharp;  // номер ноти від C0
            int k = n / 12 - 4;                        // на скільки октав від 4-ї: кожна — ×2
            int hz = k >= 0 ? NOTE4[n % 12] << k : NOTE4[n % 12] >> -k;
            buzzer(hz);
            printf("  %c%s%d %s %4d Гц  ×%d\n", c, sharp ? "#" : "", oct, sharp ? "" : " ", hz, beats);
        }
        return;
    }
}

void app_main(void) {
    // Таймер LEDC: 10 біт; частоту на кожній ноті міняє ledc_set_freq(). 80 МГц / 1024 / 1024 ≈ 76 Гц —
    // нижче цього дільник уже не дотягне, тому октави лише 3…7 (C3 = 131 Гц).
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,  // на S3 іншого режиму немає
        .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .freq_hz = 440,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t ch = {
        .gpio_num = BUZZER_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,  // поки тиша
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));

    // Програвний таймер: on_tick кожні 50 мс у задачі esp_timer (не в перериванні, тож printf можна)
    const esp_timer_create_args_t args = {.callback = on_tick, .name = "player"};
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, TICK_MS * 1000));

    printf("Зумер GPIO%d, LEDC 10 біт, тік %d мс, доля %d мс, мелодій: %d\n", BUZZER_GPIO, TICK_MS,
           TICK_MS * BEAT_TICKS, N_SONGS);
    // app_main виходить, і її задача зникає. Далі все робить таймер.
}
