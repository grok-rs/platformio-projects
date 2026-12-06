//! Мініпроєкт модуля 3 (код із заняття, порефакторений) — те саме, що cpp/src/ldr-servo.c, але Rust.
//! Світло на фоторезисторі повертає вал сервоприводу. Дільник LDR на GPIO9 (ADC1_CH8),
//! сигнал серво на GPIO14 (LEDC, 50 Гц). Нове: ковзне середнє (SMA) і один рядок логу на пів секунди.

use std::time::{Duration, Instant};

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

const SERVO_HZ: u32 = 50;
const PERIOD_US: u32 = 1_000_000 / SERVO_HZ; // 20000 мкс
const DUTY_BITS: u32 = 14; // 2^14 = 16384 кроки на період, крок ≈1,2 мкс
const MIN_US: u32 = 500; // імпульс для 0°  (калібрування вашого серво)
const MAX_US: u32 = 2500; // імпульс для 180°

const MIN_DEG: i32 = 10; // робочий хід: не впираємо вал в упори
const MAX_DEG: i32 = 170;
const DARK_MV: i32 = 50; // темно → MIN_DEG
const BRIGHT_MV: i32 = 3000; // світло → MAX_DEG

const SMA_N: usize = 8; // середнє з 8 вимірів = 160 мс
const LOOP_MS: u64 = 20; // один період серво
const LOG_EVERY: u32 = 25; // рядок логу раз на 25 циклів = 500 мс

/// Число з одного діапазону в інший; поза діапазоном — до найближчого краю.
fn map_clamp(x: i32, in_min: i32, in_max: i32, out_min: i32, out_max: i32) -> i32 {
    let x = x.clamp(in_min, in_max);
    out_min + (x - in_min) * (out_max - out_min) / (in_max - in_min)
}

/// Кут → ширина імпульсу → код заповнення. 0..180° завжди дає MIN_US..MAX_US.
fn servo_write(servo: &mut LedcDriver, deg: i32) -> Result<u32, EspError> {
    let us = MIN_US + deg as u32 * (MAX_US - MIN_US) / 180;
    servo.set_duty(us * (1 << DUTY_BITS) / PERIOD_US)?;
    Ok(us)
}

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    let adc = AdcDriver::new(p.adc1)?;
    let config = AdcChannelConfig { attenuation: DB_12, calibration: Calibration::Curve, ..Default::default() };
    let mut ldr = AdcChannelDriver::new(&adc, p.pins.gpio9, &config)?; // GPIO9 = ADC1_CH8; read() дає мВ

    let timer = LedcTimerDriver::new(
        p.ledc.timer0,
        &TimerConfig::new().frequency(Hertz(SERVO_HZ)).resolution(Resolution::Bits14),
    )?;
    let mut servo = LedcDriver::new(p.ledc.channel0, &timer, p.pins.gpio14)?;

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("Світло → серво: {DARK_MV}..{BRIGHT_MV} мВ → {MIN_DEG}..{MAX_DEG}°, SMA з {SMA_N} вимірів");

    let mv = i32::from(ldr.read()?);
    let mut buf = [mv; SMA_N]; // буфер одразу повний: без «розгону» з нуля
    let mut sum = mv * SMA_N as i32;
    let (mut i, mut last_deg, mut us) = (0, -1, 0);

    let mut wake = Instant::now();
    let mut n: u32 = 0;
    loop {
        let mv = i32::from(ldr.read()?);
        sum += mv - buf[i]; // SMA: додаємо новий вимір, віднімаємо найстаріший
        buf[i] = mv;
        i = (i + 1) % SMA_N;
        let avg = sum / SMA_N as i32;

        let deg = map_clamp(avg, DARK_MV, BRIGHT_MV, MIN_DEG, MAX_DEG);
        if deg != last_deg {
            // той самий кут не перезаписуємо
            us = servo_write(&mut servo, deg)?;
            last_deg = deg;
        }
        if n % LOG_EVERY == 0 {
            println!("U {mv:4} мВ  SMA {avg:4} мВ  кут {deg:3}°  імпульс {us:4} мкс");
        }
        // рівний крок 20 мс, хоч би скільки тривала робота (як vTaskDelayUntil у C)
        wake += Duration::from_millis(LOOP_MS);
        std::thread::sleep(wake.saturating_duration_since(Instant::now()));
        n = n.wrapping_add(1);
    }
}
