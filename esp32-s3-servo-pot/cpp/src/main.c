#include <math.h>
#include <stdio.h>
#include "driver/ledc.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Модуль 3, урок 3.5, ДЗ: потенціометр керує валом сервоприводу 1:1 (градус ручки = градус валу).
// Ручка обертається на ≈270°, серво — на 180°, тож працює лише середина ручки: 45…225° → 0…180°.
// За її межами серво стоїть на краю. Кут валу від крайнього лівого положення друкуємо, коли він змінився.
#define POT_CH     ADC_CHANNEL_3    // GPIO4 = ADC1_CH3
#define ATTEN      ADC_ATTEN_DB_12  // вхід до ≈3,1 В; середина ручки дає 0,55…2,75 В — у лінійній зоні
#define POT_VCC_MV 3300             // напруга на крайніх виводах потенціометра, мВ (поміряйте мультиметром)
#define POT_DEG    270              // повний хід ручки, ° (у багатьох 10 кОм — 300: перевірте свій)
#define SERVO_DEG  180              // хід валу SG90, °
#define SAMPLES    8                // середнє з 8 замірів АЦП проти шуму

#define SERVO_PIN  14
#define PERIOD_US  20000            // 50 Гц
#define DUTY_FULL  16384            // 14 біт: 2^14 тіків на період, крок 20000 / 16384 ≈ 1,22 мкс
// Калібрування: SG90 доходить до упорів приблизно на 500 і 2400 мкс, а не на 1000 і 2000, як в уроці.
// Почніть з 1000/2000, потім крок за кроком розширюйте, поки вал не перестане рухатися або не почне гудіти
// на упорі (гудіння = мотор тисне в упор і гріється: поверніть на 20–50 мкс назад).
#define SERVO_MIN_US 500            // імпульс для 0° (крайнє ліве положення)
#define SERVO_MAX_US 2400           // імпульс для 180°

void app_main(void) {
    adc_oneshot_unit_handle_t adc;
    adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));
    adc_oneshot_chan_cfg_t chan = {.atten = ATTEN, .bitwidth = ADC_BITWIDTH_12};
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, POT_CH, &chan));
    adc_cali_handle_t cali = NULL;
    adc_cali_curve_fitting_config_t cfg = {
        .unit_id = ADC_UNIT_1, .chan = POT_CH, .atten = ATTEN, .bitwidth = ADC_BITWIDTH_12};
    if (adc_cali_create_scheme_curve_fitting(&cfg, &cali) != ESP_OK) {
        printf("Калібрування недоступне: на чипі немає даних eFuse\n");
        cali = NULL;
    }

    // LEDC: таймер 50 Гц, 14 біт; канал на GPIO14 стартує з duty 0 (імпульсів немає, вал не смикається).
    ledc_timer_config_t timer = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_14_BIT,
                                 .timer_num = LEDC_TIMER_0, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ledc_channel_config_t ch = {.gpio_num = SERVO_PIN, .speed_mode = LEDC_LOW_SPEED_MODE,
                                .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0, .hpoint = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&ch));

    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("LEDC 50 Гц, 14 біт, крок %.2f мкс; імпульс %d…%d мкс = 0…%d°\n",
           (float)PERIOD_US / DUTY_FULL, SERVO_MIN_US, SERVO_MAX_US, SERVO_DEG);
    printf("Ручка %d°, у роботі %d…%d° → кут валу від лівого краю 0…%d°\n", POT_DEG,
           (POT_DEG - SERVO_DEG) / 2, (POT_DEG + SERVO_DEG) / 2, SERVO_DEG);
    printf("ручка(°)  вал(°)  імпульс(мкс)  duty\n");
    int last = -100;  // кут, який зараз тримає серво; -100 = ще жодного
    while (1) {
        int sum = 0;
        for (int i = 0; i < SAMPLES; i++) {
            int raw = 0;
            ESP_ERROR_CHECK(adc_oneshot_read(adc, POT_CH, &raw));
            sum += raw;
        }
        int raw = sum / SAMPLES, mv = 0;
        if (!cali || adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) mv = raw * POT_VCC_MV / 4095;

        float pot = (float)mv * POT_DEG / POT_VCC_MV;    // кут ручки від її лівого упору
        float deg = pot - (POT_DEG - SERVO_DEG) / 2.0f;  // 1:1, зсунуто на середину ручки
        if (deg < 0) deg = 0;                            // обрізаємо те, що серво не може повторити
        if (deg > SERVO_DEG) deg = SERVO_DEG;
        // Новий кут лише коли зміна більша за 0,7°: шум АЦП не перемикає 90 ↔ 91 туди-сюди.
        if (fabsf(deg - last) > 0.7f) {
            last = (int)lroundf(deg);
            int us = SERVO_MIN_US + last * (SERVO_MAX_US - SERVO_MIN_US) / SERVO_DEG;
            int duty = (us * DUTY_FULL + PERIOD_US / 2) / PERIOD_US;  // мкс → тіки, з округленням
            ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty));
            ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
            printf("%8.1f  %6d  %12d  %4d%s\n", pot, last, us, duty,
                   (last == 0 || last == SERVO_DEG) ? "  упор" : "");
        }
        vTaskDelay(pdMS_TO_TICKS(20));  // раз на кадр серво (20 мс)
    }
}
