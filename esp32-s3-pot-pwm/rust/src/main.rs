//! Модуль 3, урок 3.3, ДЗ — те саме, що cpp/src/main.c, але Rust поверх ESP-IDF.
//! RP1 (GPIO4) керує яскравістю LED на GPIO15, RP2 (GPIO5) — швидкістю мотора через 2N2222 на GPIO6.
//! Два окремі таймери LEDC, тож частоти не заважають одна одній.

use esp_idf_svc::hal::{
    adc::{
        attenuation::DB_12,
        oneshot::{AdcChannelDriver, AdcDriver, config::AdcChannelConfig},
    },
    delay::FreeRtos,
    ledc::{LedcDriver, LedcTimerDriver, Resolution, config::TimerConfig},
    peripherals::Peripherals,
    units::Hertz,
};
use esp_idf_svc::sys::EspError;

const LED_HZ: u32 = 5000; // 5 кГц × 2^12 = 20,48 МГц ≤ 80 МГц
const MOT_HZ: u32 = 20000; // 20 кГц: вище за слух; 20 кГц × 2^10 = 20,48 МГц, 12 біт уже 81,92 МГц
const MOT_DEAD: u16 = 100; // нижче цього RAW мотор вимкнено зовсім

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    let adc = AdcDriver::new(p.adc1)?;
    let chan = AdcChannelConfig { attenuation: DB_12, ..Default::default() }; // 12 біт за замовчуванням
    let mut pot_led = AdcChannelDriver::new(&adc, p.pins.gpio4, &chan)?; // GPIO4 = ADC1_CH3
    let mut pot_mot = AdcChannelDriver::new(&adc, p.pins.gpio5, &chan)?; // GPIO5 = ADC1_CH4

    // Таймер 0 — тільки LED, таймер 1 — тільки мотор. Неможлива пара f і біт — помилка тут, під час роботи.
    let led_timer =
        LedcTimerDriver::new(p.ledc.timer0, &TimerConfig::new().frequency(Hertz(LED_HZ)).resolution(Resolution::Bits12))?;
    let mot_timer =
        LedcTimerDriver::new(p.ledc.timer1, &TimerConfig::new().frequency(Hertz(MOT_HZ)).resolution(Resolution::Bits10))?;
    let mut led = LedcDriver::new(p.ledc.channel0, &led_timer, p.pins.gpio15)?;
    let mut motor = LedcDriver::new(p.ledc.channel1, &mot_timer, p.pins.gpio6)?;

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("LED: GPIO15, {LED_HZ} Гц, 12 біт | мотор: GPIO6, {MOT_HZ} Гц, 10 біт");
    let mut n = 0u32;
    loop {
        let raw_led = pot_led.read_raw()?;
        let raw_mot = pot_mot.read_raw()?;

        let led_duty = u32::from(raw_led); // 0…4095 → 0…4095
        let mot_duty = if raw_mot < MOT_DEAD { 0 } else { u32::from(raw_mot) >> 2 }; // 0…4095 → 0…1023
        led.set_duty(led_duty)?; // записали й застосували одразу (ledc_set_duty_and_update)
        motor.set_duty(mot_duty)?;

        n += 1;
        if n % 10 == 0 {
            // друк раз на ≈200 мс
            println!(
                "RP1 {raw_led:4} → LED {:3} %   RP2 {raw_mot:4} → мотор {:3} %",
                led_duty * 100 / 4096,
                mot_duty * 100 / 1024
            );
        }
        FreeRtos::delay_ms(20);
    }
}
