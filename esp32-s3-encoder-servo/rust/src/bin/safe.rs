//! Мініпроєкт модуля 3, завдання 2 «Сейф» — те саме, що cpp/src/safe.c, але Rust.
//! Крутите в один бік — поточна цифра росте 0 → 9 → 0. Перше клацання в інший бік підтверджує
//! цифру і починає наступну з 0 (як на кодовому замку з диском). Після останньої цифри зміна
//! напрямку перевіряє код. Кнопка — скинути набране (це теж спроба). Три спроби — тривога і блок
//! до перезавантаження. Вірний код — мелодія, замок-серво відчиняється, реле вмикається.

use std::io::Write;

use esp_idf_svc::hal::{
    delay::FreeRtos,
    gpio::{Input, PinDriver, Pull},
    ledc::{LedcDriver, LedcTimerDriver, LowSpeed, Resolution, config::TimerConfig},
    peripherals::Peripherals,
    units::Hertz,
};
use esp_idf_svc::sys::EspError;

const SECRET: &[u8] = b"2580"; // код сейфа: від 1 до 8 цифр
const PIN_LEN: usize = SECRET.len();
const MAX_TRIES: u32 = 3;
const LOCK_DEG: u32 = 0; // ригель засунутий
const OPEN_DEG: u32 = 90; // ригель відсунутий
const DEBOUNCE_MS: u32 = 20;

const _: () = assert!(PIN_LEN >= 1 && PIN_LEN <= 8, "PIN: від 1 до 8 цифр");

/// Таблиця переходів, крок лише у стані спокою 11 (пояснення — у servo.rs).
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
            2.. => 1,
            ..=-2 => -1,
            _ => 0,
        };
        self.acc = 0;
        step
    }
}

/// true — щойно натиснули (рівень 0 тримається DEBOUNCE_MS).
struct Button {
    stable: bool,
    count: u32,
}

impl Button {
    fn pressed(&mut self, sw: &PinDriver<Input>) -> bool {
        let raw = sw.is_high();
        if raw == self.stable {
            self.count = 0;
            return false;
        }
        self.count += 1;
        if self.count < DEBOUNCE_MS {
            return false;
        }
        self.stable = raw;
        self.count = 0;
        !self.stable
    }
}

/// Усе залізо сейфа: замок, реле, зумер.
struct Hw<'d> {
    servo: LedcDriver<'d>,
    relay: PinDriver<'d, esp_idf_svc::hal::gpio::Output>,
    buz_timer: LedcTimerDriver<'d, LowSpeed>,
    buz: LedcDriver<'d>,
}

impl Hw<'_> {
    fn servo_write(&mut self, deg: u32) -> Result<(), EspError> {
        // 50 Гц, 14 біт: 500..2500 мкс = 0..180°
        let us = 500 + deg * 2000 / 180;
        self.servo.set_duty(us * (1 << 14) / 20_000)
    }

    fn tone(&mut self, hz: u32) -> Result<(), EspError> {
        if hz > 0 {
            self.buz_timer.set_frequency(Hertz(hz))?;
        }
        self.buz.set_duty(if hz > 0 { 512 } else { 0 })
    }

    /// Мелодія блокує цикл — під час неї вводити все одно нічого.
    fn play(&mut self, notes: &[u32], ms: u32) -> Result<(), EspError> {
        for &hz in notes {
            self.tone(hz)?;
            FreeRtos::delay_ms(ms);
        }
        self.tone(0)
    }
}

struct Safe {
    tries: u32,     // використані спроби
    pos: Option<usize>, // скільки цифр уже почато; None — відчинено
    dir: i32,       // напрямок поточної цифри: +1 або −1
    code: [u8; 8],  // набрані цифри
}

fn flush() {
    std::io::stdout().flush().ok(); // рядок без '\n' інакше сидить у буфері
}

impl Safe {
    fn prompt(&mut self) {
        self.pos = Some(0);
        print!("Спроба {}/{MAX_TRIES}: ", self.tries + 1);
        flush();
    }

    /// Спробу витрачено (невірний код або скидання). Після третьої — тривога і блок.
    fn attempt_failed(&mut self, hw: &mut Hw, why: &str) -> Result<(), EspError> {
        self.tries += 1;
        println!(" — {why}");
        if self.tries < MAX_TRIES {
            self.prompt();
            return Ok(());
        }
        println!("Спроби вичерпано. ТРИВОГА! Блок до перезавантаження (кнопка RST)");
        for _ in 0..3 {
            hw.play(&[880, 660, 880, 660, 880, 660, 880, 660], 250)?;
        }
        loop {
            FreeRtos::delay_ms(1000); // нічого не реагує; живий лише RST
        }
    }

    fn on_tick(&mut self, hw: &mut Hw, d: i32) -> Result<(), EspError> {
        let Some(pos) = self.pos else { return Ok(()) };
        if pos == 0 || d != self.dir {
            // перше клацання спроби або зміна напрямку
            if pos == PIN_LEN {
                // останню цифру підтверджено → перевірка
                if self.code[..PIN_LEN] == *SECRET {
                    println!(" — ВІДЧИНЕНО");
                    hw.play(&[523, 659, 784, 1047], 150)?; // До-Мі-Соль-До
                    hw.servo_write(OPEN_DEG)?;
                    hw.relay.set_high()?;
                    println!("Замок {OPEN_DEG}°, реле увімкнене. Кнопка — зачинити");
                    self.pos = None; // відчинено: енкодер ігноруємо до кнопки
                } else {
                    self.attempt_failed(hw, "невірно")?;
                }
                return Ok(());
            }
            self.dir = d;
            self.code[pos] = b'0'; // нова цифра починається з 0
            self.pos = Some(pos + 1);
            print!("0");
        } else {
            let c = &mut self.code[pos - 1];
            *c = if *c == b'9' { b'0' } else { *c + 1 }; // 9 → 0 по колу
            print!("\x08{}", *c as char); // \b — курсор на символ назад, нова цифра поверх старої
        }
        flush();
        Ok(())
    }
}

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    let clk = PinDriver::input(p.pins.gpio5, Pull::Up)?;
    let dt = PinDriver::input(p.pins.gpio6, Pull::Up)?;
    let sw = PinDriver::input(p.pins.gpio7, Pull::Up)?;

    let t0 = LedcTimerDriver::new(p.ledc.timer0, &TimerConfig::new().frequency(Hertz(50)).resolution(Resolution::Bits14))?;
    let t1 = LedcTimerDriver::new(p.ledc.timer1, &TimerConfig::new().frequency(Hertz(1000)).resolution(Resolution::Bits10))?;
    let mut hw = Hw {
        servo: LedcDriver::new(p.ledc.channel0, &t0, p.pins.gpio14)?,
        // HIGH → BC547 відкритий → модуль реле (active-LOW) увімкнений
        relay: PinDriver::output(p.pins.gpio2)?,
        buz: LedcDriver::new(p.ledc.channel1, &t1, p.pins.gpio15)?,
        buz_timer: t1,
    };
    hw.relay.set_low()?;
    hw.buz.set_duty(0)?;
    hw.servo_write(LOCK_DEG)?;

    let mut enc = Encoder { last: 3, acc: 0 };
    let mut btn = Button { stable: true, count: 0 };
    let mut safe = Safe { tries: 0, pos: Some(0), dir: 0, code: [0; 8] };

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("Сейф: PIN з {PIN_LEN} цифр. Крутіть — цифра росте, інший бік — наступна цифра, кнопка — скинути");
    safe.prompt();

    loop {
        let d = enc.step(&clk, &dt);
        if d != 0 {
            safe.on_tick(&mut hw, d)?;
        }
        if btn.pressed(&sw) {
            match safe.pos {
                None => {
                    // було відчинено → зачиняємо, лічильник спроб з нуля
                    hw.servo_write(LOCK_DEG)?;
                    hw.relay.set_low()?;
                    safe.tries = 0;
                    println!("Зачинено");
                    safe.prompt();
                }
                Some(0) => {} // порожню спробу не рахуємо
                Some(_) => safe.attempt_failed(&mut hw, "скинуто")?, // скидання — теж спроба
            }
        }
        FreeRtos::delay_ms(1);
    }
}
