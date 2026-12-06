//! Мініпроєкт модуля 3, завдання 3 «Калькулятор» — те саме, що cpp/src/calc.c, але Rust.
//! Енкодер — перше число, кнопка; енкодер — дія (+ - × ÷), кнопка; енкодер — друге число, кнопка.
//! Рядок у консолі росте на місці: 234 → 234 + → 234 + 77 → 234 + 77 = 311. Змінене поле
//! стираємо символами '\b' і друкуємо заново.

use std::io::Write;
use std::time::{Duration, Instant};

use esp_idf_svc::hal::{
    delay::FreeRtos,
    gpio::{Input, PinDriver, Pull},
    peripherals::Peripherals,
};
use esp_idf_svc::sys::EspError;

const DEBOUNCE_MS: u32 = 20;
const MAX_NUM: i32 = 9999; // числа 0..9999
const FAST: Duration = Duration::from_millis(40); // клацання частіше за 40 мс — крок 10 замість 1

/// Поле дії — знак і пробіл після нього. × і ÷ — два байти UTF-8, але одна клітинка екрана.
const OPS: [&str; 4] = ["+ ", "- ", "× ", "÷ "];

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

/// Переписати поле в кінці рядка: shown — скільки клітинок воно займає зараз.
fn redraw(shown: usize, text: &str, width: usize) -> usize {
    let mut out = "\x08".repeat(shown) + text;
    if width < shown {
        // нове поле коротше — затираємо хвіст
        out += &" ".repeat(shown - width);
        out += &"\x08".repeat(shown - width);
    }
    print!("{out}");
    std::io::stdout().flush().ok(); // рядок без '\n' інакше сидить у буфері
    width
}

fn show_result(a: i32, op: usize, b: i32) {
    let r = match op {
        0 => format!("{}", a + b),
        1 => format!("{}", a - b),
        2 => format!("{}", a * b),
        _ if b == 0 => "помилка: ділення на 0".to_string(),
        _ if a % b == 0 => format!("{}", a / b),
        _ => {
            let x = (a * 100 + b / 2) / b; // два знаки після коми, з округленням
            format!("{}.{:02}", x / 100, x % 100)
        }
    };
    println!(" = {r}");
}

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;
    let clk = PinDriver::input(p.pins.gpio5, Pull::Up)?;
    let dt = PinDriver::input(p.pins.gpio6, Pull::Up)?;
    let sw = PinDriver::input(p.pins.gpio7, Pull::Up)?;

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("Калькулятор: енкодер — число або дія, кнопка — далі. Швидке обертання — крок 10");

    let mut enc = Encoder { last: 3, acc: 0 };
    let mut btn = Button { stable: true, count: 0 };
    let mut stage = 0; // 0 — перше число, 1 — дія, 2 — друге число
    let (mut a, mut op, mut b) = (0i32, 0usize, 0i32);
    let mut shown = 0; // ширина поля, яке зараз редагуємо (0 — ще нічого не надруковано)
    let mut last_tick = Instant::now();

    loop {
        let d = enc.step(&clk, &dt);
        if d != 0 {
            let step = if last_tick.elapsed() < FAST { 10 } else { 1 };
            last_tick = Instant::now();
            if stage == 1 {
                op = (op as i32 + d).rem_euclid(4) as usize; // по колу в обидва боки
                shown = redraw(shown, OPS[op], 2);
            } else {
                let v = if stage == 0 { &mut a } else { &mut b };
                *v = (*v + d * step).clamp(0, MAX_NUM);
                let text = v.to_string();
                shown = redraw(shown, &text, text.len());
            }
        }

        if btn.pressed(&sw) {
            if stage != 1 && shown == 0 {
                redraw(0, "0", 1); // число ще не крутили — показуємо 0
            }
            if stage == 0 {
                print!(" ");
                shown = redraw(0, OPS[op], 2); // «234 + »
                stage = 1;
            } else if stage == 1 {
                shown = 0;
                stage = 2;
            } else {
                show_result(a, op, b);
                (a, op, b) = (0, 0, 0);
                shown = 0;
                stage = 0;
            }
        }
        FreeRtos::delay_ms(1);
    }
}
