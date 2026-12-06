#include <stdio.h>
#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ДЗ 3.3: RP1 (GPIO4) керує яскравістю LED на GPIO15,
// RP2 (GPIO5) — швидкістю мотора через 2N2222 на GPIO6.
// Два окремі таймери LEDC, тож частоти не заважають одна одній.
#define LED_GPIO    15
#define MOTOR_GPIO  6
#define POT_LED_CH  ADC_CHANNEL_3      // GPIO4 = ADC1_CH3
#define POT_MOT_CH  ADC_CHANNEL_4      // GPIO5 = ADC1_CH4

#define LED_HZ      5000               // 5 кГц × 2^12 = 20,48 МГц ≤ 80 МГц
#define LED_BITS    LEDC_TIMER_12_BIT  // 0…4095, як у АЦП
#define MOT_HZ      20000              // 20 кГц: вище за слух
#define MOT_BITS    LEDC_TIMER_10_BIT  // 20 кГц × 2^10 = 20,48 МГц; 12 біт уже 81,92 МГц
#define MOT_DEAD    100                // нижче цього RAW мотор вимкнено зовсім

static void pwm_timer(ledc_timer_t timer, uint32_t hz, ledc_timer_bit_t bits) {
    ledc_timer_config_t cfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,  // на S3 іншого режиму немає
        .timer_num = timer,
        .duty_resolution = bits,
        .freq_hz = hz,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&cfg));  // неможлива пара f і біт — помилка тут, під час роботи
}

static void pwm_channel(ledc_channel_t ch, ledc_timer_t timer, int gpio) {
    ledc_channel_config_t cfg = {
        .gpio_num = gpio,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = ch,
        .timer_sel = timer,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&cfg));
}

static void pwm_set(ledc_channel_t ch, uint32_t duty) {
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, ch, duty));  // записали нове значення…
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, ch));     // …і застосували його
}

void app_main(void) {
    adc_oneshot_unit_handle_t adc;
    adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));
    adc_oneshot_chan_cfg_t chan = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, POT_LED_CH, &chan));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, POT_MOT_CH, &chan));

    pwm_timer(LEDC_TIMER_0, LED_HZ, LED_BITS);  // таймер 0 — тільки LED
    pwm_timer(LEDC_TIMER_1, MOT_HZ, MOT_BITS);  // таймер 1 — тільки мотор
    pwm_channel(LEDC_CHANNEL_0, LEDC_TIMER_0, LED_GPIO);
    pwm_channel(LEDC_CHANNEL_1, LEDC_TIMER_1, MOTOR_GPIO);

    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("LED: GPIO%d, %d Гц, 12 біт | мотор: GPIO%d, %d Гц, 10 біт\n", LED_GPIO, LED_HZ, MOTOR_GPIO, MOT_HZ);
    int n = 0;
    while (1) {
        int raw_led = 0, raw_mot = 0;
        ESP_ERROR_CHECK(adc_oneshot_read(adc, POT_LED_CH, &raw_led));
        ESP_ERROR_CHECK(adc_oneshot_read(adc, POT_MOT_CH, &raw_mot));

        uint32_t led = (uint32_t)raw_led;                         // 0…4095 → 0…4095
        uint32_t mot = raw_mot < MOT_DEAD ? 0 : (uint32_t)raw_mot >> 2;  // 0…4095 → 0…1023
        pwm_set(LEDC_CHANNEL_0, led);
        pwm_set(LEDC_CHANNEL_1, mot);

        if (++n % 10 == 0) {  // друк раз на ≈200 мс
            printf("RP1 %4d → LED %3lu %%   RP2 %4d → мотор %3lu %%\n",
                   raw_led, (unsigned long)(led * 100 / 4096), raw_mot, (unsigned long)(mot * 100 / 1024));
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
