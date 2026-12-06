//! Мініпроєкт модуля 3, завдання 1 «Керування сервоприводом» — те саме, що cpp/src/servo.c, але Rust.
//! Клацання енкодера повертає вал на крок у той самий бік. Коротке натискання кнопки ділить крок
//! навпіл: 8° → 4° → 2° → 1° → знову 8°. Довге (0,8 с) — вал у центр, 90°.
//! На краю (0° або 180°) спроба крутити далі — короткий писк зумера.

use std::time::{Duration, Instant};

use esp_idf_svc::hal::{
    delay::FreeRtos,
    gpio::{Input, PinDriver, Pull},
    ledc::{LedcDriver, LedcTimerDriver, LowSpeed, Resolution, config::TimerConfig},
    peripherals::Peripherals,
    units::Hertz,
};
use esp_idf_svc::sys::EspError;

const PERIOD_US: u32 = 20_000; // 50 Гц
const MIN_US: u32 = 500; // 0°   (калібрування: якщо на краю серво дзижчить — звузьте)
const MAX_US: u32 = 2500; // 180°

const STEP_MAX: i32 = 8; // крок на клацання, градусів; після 1° знову 8°
const LONG: Duration = Duration::from_millis(800); // утримання довше — центр
const DEBOUNCE_MS: u32 = 20; // кнопка має бути стабільною стільки мс
const BEEP_HZ: u32 = 2000;
const BEEP: Duration = Duration::from_millis(60);

/// Квадратурний декодер за таблицею переходів (урок 3.6): індекс = (старий стан << 2) | новий.
/// +1 і −1 — дозволені кроки, 0 — «не змінився» або неможливий стрибок (брязкіт, пропуск).
/// Клацання KY-040 — це повний цикл з 4 переходів, тож крок віддаємо лише в стані спокою 11.
struct Encoder {
    last: usize,
    acc: i32,
}

impl Encoder {
    fn step(&mut self, clk: &PinDriver<Input>, dt: &PinDriver<Input>) -> i32 {
        const TABLE: [i32; 16] = [0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0];
        let now = (usize::from(clk.is_high()) << 1) | usize::from(dt.is_high());
        if now == self.last {
            return 0;
        }
        self.acc += TABLE[(self.last << 2) | now];
        self.last = now;
        if now != 3 {
            return 0;
        }
        let step = match self.acc {
            2.. => 1, // ±4 — чисте клацання, ±2..3 — з пропусками
            ..=-2 => -1,
            _ => 0,
        };
        self.acc = 0;
        step
    }
}

/// Кнопка з антибрязкотом: Short — коротке натискання (на відпусканні), Long — довге (поки ще тримають).
#[derive(PartialEq)]
enum Press {
    None,
    Short,
    Long,
}

struct Button {
    stable: bool,
    count: u32,
    down_at: Instant,
    long_done: bool,
}

impl Button {
    fn event(&mut self, sw: &PinDriver<Input>) -> Press {
        let raw = sw.is_high();
        if raw == self.stable {
            self.count = 0;
        } else {
            self.count += 1; // викликаємо раз на 1 мс, тож лічильник = мілісекунди
            if self.count >= DEBOUNCE_MS {
                self.stable = raw;
                self.count = 0;
                if !self.stable {
                    self.down_at = Instant::now();
                    self.long_done = false;
                } else if !self.long_done {
                    return Press::Short;
                }
            }
        }
        if !self.stable && !self.long_done && self.down_at.elapsed() >= LONG {
            self.long_done = true;
            return Press::Long;
        }
        Press::None
    }
}

fn servo_write(servo: &mut LedcDriver, deg: i32) -> Result<(), EspError> {
    let us = MIN_US + deg as u32 * (MAX_US - MIN_US) / 180;
    servo.set_duty(us * (1 << 14) / PERIOD_US)
}

/// Зумер на окремому таймері LEDC: частота = висота тону, заповнення 50 % = звук, 0 = тиша.
fn tone(timer: &mut LedcTimerDriver<LowSpeed>, buz: &mut LedcDriver, hz: u32) -> Result<(), EspError> {
    if hz > 0 {
        timer.set_frequency(Hertz(hz))?;
    }
    buz.set_duty(if hz > 0 { 512 } else { 0 })
}

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    // KY-040: CLK = A, DT = B, SW — кнопка на GND; на SW модуль підтяжки не має
    let clk = PinDriver::input(p.pins.gpio5, Pull::Up)?;
    let dt = PinDriver::input(p.pins.gpio6, Pull::Up)?;
    let sw = PinDriver::input(p.pins.gpio7, Pull::Up)?;

    let t0 = LedcTimerDriver::new(p.ledc.timer0, &TimerConfig::new().frequency(Hertz(50)).resolution(Resolution::Bits14))?;
    let mut servo = LedcDriver::new(p.ledc.channel0, &t0, p.pins.gpio14)?;
    // пасивний зумер на GPIO15: йому потрібна частота, а не просто HIGH
    let mut t1 = LedcTimerDriver::new(p.ledc.timer1, &TimerConfig::new().frequency(Hertz(BEEP_HZ)).resolution(Resolution::Bits10))?;
    let mut buz = LedcDriver::new(p.ledc.channel1, &t1, p.pins.gpio15)?;
    buz.set_duty(0)?;

    let mut enc = Encoder { last: 3, acc: 0 };
    let mut btn = Button { stable: true, count: 0, down_at: Instant::now(), long_done: false };
    let (mut angle, mut step) = (90, STEP_MAX);
    let mut beep_end: Option<Instant> = None;
    servo_write(&mut servo, angle)?;
    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("Серво з енкодером: клацання = крок, кнопка = крок навпіл (8-4-2-1), довго = центр");
    println!("Кут  90°, крок 8°");

    loop {
        let dir = enc.step(&clk, &dt);
        if dir != 0 {
            let next = (angle + dir * step).clamp(0, 180);
            if next == angle {
                // уже на краю, а крутять далі
                tone(&mut t1, &mut buz, BEEP_HZ)?;
                beep_end = Some(Instant::now() + BEEP);
                println!("Край {angle}°: далі не можна");
            } else {
                angle = next;
                servo_write(&mut servo, angle)?;
                println!("Кут {angle:3}°, крок {step}°");
            }
        }

        match btn.event(&sw) {
            Press::Short => {
                step = if step > 1 { step / 2 } else { STEP_MAX };
                println!("Крок {step}°");
            }
            Press::Long => {
                angle = 90;
                servo_write(&mut servo, angle)?;
                println!("Центр: кут  90°");
            }
            Press::None => {}
        }

        if beep_end.is_some_and(|t| Instant::now() >= t) {
            // писк вимикаємо без delay: енкодер не чекає
            tone(&mut t1, &mut buz, 0)?;
            beep_end = None;
        }
        FreeRtos::delay_ms(1); // опитування раз на 1 мс (FREERTOS_HZ = 1000)
    }
}
