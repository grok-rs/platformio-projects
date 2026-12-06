//! Модуль 4, урок 4.1, ДЗ — те саме, що cpp/src/main.c, але Rust поверх ESP-IDF.
//! Дві плати, один UART. Кнопка на ESP32-S3 → байт 'T' → STM32 перемикає свій LED (PC13).
//! Кнопка KEY на STM32 → байт 'T' → ESP32-S3 перемикає свій LED (GPIO15).

use std::time::{Duration, Instant};

use esp_idf_svc::hal::{
    delay::{FreeRtos, TickType},
    gpio::{AnyIOPin, PinDriver, Pull},
    peripherals::Peripherals,
    uart::{UartDriver, config::Config},
    units::Hertz,
};
use esp_idf_svc::sys::EspError;

const BAUD: u32 = 9600; // спершу 9600; потім 115200 — на ОБОХ платах однаково
const CMD_TOGGLE: u8 = b'T'; // протокол: один байт, «перемкни світлодіод»
const DEBOUNCE: Duration = Duration::from_millis(30); // рівень кнопки має протриматися 30 мс

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;
    let mut led = PinDriver::output(p.pins.gpio15)?; // через 220 Ом на GND
    let btn = PinDriver::input(p.pins.gpio21, Pull::Up)?; // кнопка на GND: натиснута = low

    // UART1 (UART0 — це GPIO43/44, роз'єм «COM»). 8N1 — значення за замовчуванням у Config.
    // Драйвер ставить кільцевий буфер RX у RAM: 2 × апаратне FIFO (128 Б) = 256 Б, як у C-версії.
    let link = UartDriver::new(
        p.uart1,
        p.pins.gpio17, // TX → PA3 (USART2_RX) Black Pill
        p.pins.gpio18, // RX ← PA2 (USART2_TX) Black Pill
        Option::<AnyIOPin>::None, // без CTS
        Option::<AnyIOPin>::None, // без RTS
        &Config::new().baudrate(Hertz(BAUD)),
    )?;

    FreeRtos::delay_ms(2000); // монітор порту встигає під'єднатися після прошивки
    println!("UART1 {BAUD} 8N1: TX GPIO17 -> PA3, RX GPIO18 <- PA2. Кнопка GPIO21, LED GPIO15");

    let mut led_on = false;
    let (mut last_read, mut stable) = (true, true); // відпущена кнопка = high
    let mut last_change = Instant::now();
    let mut presses = 0;
    loop {
        // 1) Прийом: чекаємо байт до 10 мс. Це заодно й темп циклу — окремий delay не потрібен.
        let mut rx = [0u8; 1];
        if link.read(&mut rx, TickType::new_millis(10).ticks())? == 1 {
            match rx[0] {
                CMD_TOGGLE => {
                    led_on = !led_on;
                    led.set_level(led_on.into())?;
                    println!("RX 'T' (0x54) від STM32 -> LED {}", if led_on { "ON" } else { "OFF" });
                }
                b'\r' | b'\n' => {}
                b => println!("RX 0x{b:02X} — невідома команда, пропускаю"), // сміття = часто різна швидкість
            }
        }

        // 2) Кнопка: новий рівень приймаємо, коли він не змінювався DEBOUNCE
        let r = btn.is_high();
        if r != last_read {
            last_read = r;
            last_change = Instant::now(); // відскок — відлік заново
        }
        if last_change.elapsed() >= DEBOUNCE && r != stable {
            stable = r;
            if !stable {
                // натиснули
                link.write(&[CMD_TOGGLE])?;
                presses += 1;
                println!("BTN #{presses} -> TX 'T' (0x54) на STM32");
            }
        }
    }
}
