#include <stdio.h>
#include "driver/ledc.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Мініпроєкт модуля 3 (код із заняття, порефакторений): світло на фоторезисторі повертає вал
// сервоприводу. Дільник LDR на GPIO9 (ADC1_CH8), сигнал серво на GPIO14 (LEDC, 50 Гц).
// Нове: ковзне середнє (SMA) проти тремтіння і один рядок логу на пів секунди.
#define LDR_CH      ADC_CHANNEL_8    // GPIO9 = ADC1_CH8
#define ATTEN       ADC_ATTEN_DB_12  // вхід до ≈3,1 В

#define SERVO_PIN   14
#define SERVO_HZ    50
#define PERIOD_US   (1000000 / SERVO_HZ)  // 20000 мкс; дужки обов'язкові, бо це макрос
#define DUTY_BITS   14                    // 2^14 = 16384 кроки на період, крок ≈1,2 мкс
#define MIN_US      500                   // імпульс для 0°  (калібрування вашого серво)
#define MAX_US      2500                  // імпульс для 180°

#define MIN_DEG     10    // робочий хід: не впираємо вал в упори
#define MAX_DEG     170
#define DARK_MV     50    // темно → MIN_DEG
#define BRIGHT_MV   3000  // світло → MAX_DEG

#define SMA_N       8     // середнє з 8 вимірів = 160 мс
#define LOOP_MS     20    // один період серво: частіше оновлювати немає сенсу
#define LOG_EVERY   25    // рядок логу раз на 25 циклів = 500 мс

static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;

static void ldr_init(void) {
    adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));
    adc_oneshot_chan_cfg_t chan = {.atten = ATTEN, .bitwidth = ADC_BITWIDTH_12};
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, LDR_CH, &chan));
    adc_cali_curve_fitting_config_t cfg = {
        .unit_id = ADC_UNIT_1, .chan = LDR_CH, .atten = ATTEN, .bitwidth = ADC_BITWIDTH_12};
    ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(&cfg, &cali));
}

static void servo_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
        .duty_resolution = DUTY_BITS, .freq_hz = SERVO_HZ, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ledc_channel_config_t ch = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0,
        .gpio_num = SERVO_PIN, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
}

static int read_mv(void) {
    int raw = 0, mv = 0;
    ESP_ERROR_CHECK(adc_oneshot_read(adc, LDR_CH, &raw));
    ESP_ERROR_CHECK(adc_cali_raw_to_voltage(cali, raw, &mv));
    return mv;
}

// Число з одного діапазону в інший; поза діапазоном — до найближчого краю.
static int map_clamp(int x, int in_min, int in_max, int out_min, int out_max) {
    if (x < in_min) x = in_min;
    if (x > in_max) x = in_max;
    return out_min + (x - in_min) * (out_max - out_min) / (in_max - in_min);
}

// Кут → ширина імпульсу → код заповнення. 0..180° завжди дає MIN_US..MAX_US.
static int servo_write(int deg) {
    int us = MIN_US + deg * (MAX_US - MIN_US) / 180;
    uint32_t duty = (uint32_t)us * (1 << DUTY_BITS) / PERIOD_US;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
    return us;
}

void app_main(void) {
    ldr_init();
    servo_init();
    vTaskDelay(pdMS_TO_TICKS(2000));  // монітор порту встигає під'єднатися після прошивки
    printf("Світло → серво: %d..%d мВ → %d..%d°, SMA з %d вимірів\n", DARK_MV, BRIGHT_MV, MIN_DEG, MAX_DEG, SMA_N);

    int buf[SMA_N], sum = 0, i = 0, last_deg = -1, us = 0;
    int mv = read_mv();
    for (int k = 0; k < SMA_N; k++) buf[k] = mv;  // буфер одразу повний: без «розгону» з нуля
    sum = mv * SMA_N;

    TickType_t wake = xTaskGetTickCount();
    for (unsigned n = 0;; n++) {
        mv = read_mv();
        sum += mv - buf[i];  // SMA: додаємо новий вимір, віднімаємо найстаріший
        buf[i] = mv;
        i = (i + 1) % SMA_N;
        int avg = sum / SMA_N;

        int deg = map_clamp(avg, DARK_MV, BRIGHT_MV, MIN_DEG, MAX_DEG);
        if (deg != last_deg) {  // той самий кут не перезаписуємо
            us = servo_write(deg);
            last_deg = deg;
        }
        if (n % LOG_EVERY == 0) printf("U %4d мВ  SMA %4d мВ  кут %3d°  імпульс %4d мкс\n", mv, avg, deg, us);
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(LOOP_MS));  // рівний крок 20 мс, хоч би скільки тривала робота
    }
}
