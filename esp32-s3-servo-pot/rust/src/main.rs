//! Модуль 3, урок 3.5, ДЗ — те саме, що cpp/src/main.c, але Rust поверх ESP-IDF.
//! Потенціометр керує валом сервоприводу 1:1 (градус ручки = градус валу).
//! Ручка обертається на ≈270°, серво — на 180°, тож працює лише середина ручки: 45…225° → 0…180°.
//! За її межами серво стоїть на краю. Кут валу від крайнього лівого положення друкуємо, коли він змінився.

use esp_idf_svc::hal::{
    adc::{
        attenuation::DB_12,
        oneshot::{
            AdcChannelDriver, AdcDriver,
            config::{AdcChannelConfig, Calibration},
        },
    },
    delay::FreeRtos,
    ledc::{LedcDriver, LedcTimerDriver, Resolution, config::TimerConfig},
    peripherals::Peripherals,
    units::Hertz,
};
use esp_idf_svc::sys::EspError;

const POT_VCC_MV: f32 = 3300.0; // напруга на крайніх виводах потенціометра, мВ (поміряйте мультиметром)
const POT_DEG: i32 = 270; // повний хід ручки, ° (у багатьох 10 кОм — 300: перевірте свій)
const SERVO_DEG: i32 = 180; // хід валу SG90, °
const SAMPLES: u32 = 8; // середнє з 8 замірів АЦП проти шуму

const PERIOD_US: u32 = 20_000; // 50 Гц
const DUTY_FULL: u32 = 16_384; // 14 біт: 2^14 тіків на період, крок 20000 / 16384 ≈ 1,22 мкс
// Калібрування: SG90 доходить до упорів приблизно на 500 і 2400 мкс, а не на 1000 і 2000, як в уроці.
// Почніть з 1000/2000 і розширюйте, поки вал рухається; гудіння на упорі — поверніть на 20–50 мкс назад.
const SERVO_MIN_US: i32 = 500; // імпульс для 0° (крайнє ліве положення)
const SERVO_MAX_US: i32 = 2400; // імпульс для 180°

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    let adc = AdcDriver::new(p.adc1)?;
    // Калібрування з eFuse (curve fitting); якщо даних немає, new() поверне помилку.
    let config = AdcChannelConfig { attenuation: DB_12, calibration: Calibration::Curve, ..Default::default() };
    let mut pot_ch = AdcChannelDriver::new(&adc, p.pins.gpio4, &config)?; // GPIO4 = ADC1_CH3

    // LEDC: таймер 50 Гц, 14 біт; канал на GPIO14 стартує з duty 0 (імпульсів немає, вал не смикається).
    let timer = LedcTimerDriver::new(
        p.ledc.timer0,
        &TimerConfig::new().frequency(Hertz(50)).resolution(Resolution::Bits14),
    )?;
    let mut servo = LedcDriver::new(p.ledc.channel0, &timer, p.pins.gpio14)?;
    servo.set_duty(0)?;

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!(
        "LEDC 50 Гц, 14 біт, крок {:.2} мкс; імпульс {SERVO_MIN_US}…{SERVO_MAX_US} мкс = 0…{SERVO_DEG}°",
        PERIOD_US as f32 / DUTY_FULL as f32
    );
    println!(
        "Ручка {POT_DEG}°, у роботі {}…{}° → кут валу від лівого краю 0…{SERVO_DEG}°",
        (POT_DEG - SERVO_DEG) / 2,
        (POT_DEG + SERVO_DEG) / 2
    );
    println!("ручка(°)  вал(°)  імпульс(мкс)  duty");
    let mut last: i32 = -100; // кут, який зараз тримає серво; -100 = ще жодного
    loop {
        let mut sum: u32 = 0;
        for _ in 0..SAMPLES {
            sum += u32::from(pot_ch.read_raw()?);
        }
        let raw = (sum / SAMPLES) as u16;
        let mv = pot_ch.raw_to_mv(raw)?;

        let pot = f32::from(mv) * POT_DEG as f32 / POT_VCC_MV; // кут ручки від її лівого упору
        let deg = (pot - (POT_DEG - SERVO_DEG) as f32 / 2.0) // 1:1, зсунуто на середину ручки
            .clamp(0.0, SERVO_DEG as f32); // обрізаємо те, що серво не може повторити
        // Новий кут лише коли зміна більша за 0,7°: шум АЦП не перемикає 90 ↔ 91 туди-сюди.
        if (deg - last as f32).abs() > 0.7 {
            last = deg.round() as i32;
            let us = SERVO_MIN_US + last * (SERVO_MAX_US - SERVO_MIN_US) / SERVO_DEG;
            let duty = (us as u32 * DUTY_FULL + PERIOD_US / 2) / PERIOD_US; // мкс → тіки, з округленням
            servo.set_duty(duty)?;
            let stop = if last == 0 || last == SERVO_DEG { "  упор" } else { "" };
            println!("{pot:8.1}  {last:6}  {us:12}  {duty:4}{stop}");
        }
        FreeRtos::delay_ms(20); // раз на кадр серво (20 мс)
    }
}
