//! Модуль 4, урок 4.1, ДЗ — те саме, що stm32/src/main.c, але Rust (Embassy) замість HAL.
//! Кнопка KEY (PA0) → байт 'T' по USART2 → ESP32-S3 перемикає свій LED (GPIO15).
//! Байт 'T' від ESP32-S3 → перемикаємо свій LED (PC13).
//! Лог іде не в UART (він зайнятий зв'язком), а через ST-Link: defmt + RTT, його показує `probe-rs run`.

#![no_std]
#![no_main]

use defmt::info;
use defmt_rtt as _; // транспорт логу: RTT через SWD
use embassy_executor::Spawner;
use embassy_stm32::{
    bind_interrupts,
    exti::{self, ExtiInput},
    gpio::{Level, Output, Pull, Speed},
    peripherals,
    rcc::*,
    time::Hertz,
    usart::{self, BufferedUart, BufferedUartRx},
};
use embassy_time::Timer;
use embedded_io_async::{Read, Write};
use panic_probe as _;

const BAUD: u32 = 9600; // так само, як BAUD в ESP32-S3; потім 115200 на ОБОХ платах
const CMD_TOGGLE: u8 = b'T'; // протокол: один байт, «перемкни світлодіод»

// Які переривання обслуговує Embassy: USART2 (кільцеві буфери) і лінія EXTI0 (кнопка на PA0)
bind_interrupts!(struct Irqs {
    USART2 => usart::BufferedInterruptHandler<peripherals::USART2>;
    EXTI0 => exti::InterruptHandler<embassy_stm32::interrupt::typelevel::EXTI0>;
});

/// Задача прийому: спить, доки в буфері RX немає байта; 'T' — перемкнути LED
#[embassy_executor::task]
async fn rx_task(mut rx: BufferedUartRx<'static>, mut led: Output<'static>) {
    let mut buf = [0u8; 1];
    loop {
        match rx.read(&mut buf).await {
            Ok(_) if buf[0] == CMD_TOGGLE => {
                led.toggle();
                // PC13 вмикається нулем: низький рівень = LED світить
                info!("RX 'T' від ESP32-S3 -> LED {}", if led.is_set_low() { "ON" } else { "OFF" });
            }
            Ok(_) if buf[0] == b'\r' || buf[0] == b'\n' => {}
            Ok(_) => info!("RX 0x{:02X} — невідома команда, пропускаю", buf[0]),
            Err(e) => info!("помилка прийому: {}", e), // переповнення, шум, кадр — драйвер приймає далі
        }
    }
}

#[embassy_executor::main]
async fn main(spawner: Spawner) {
    // 25 МГц HSE / 25 = 1 МГц; × 200 = 200 МГц; / 2 = 100 МГц SYSCLK. APB1 ≤ 50 МГц, тому /2.
    let mut cfg = embassy_stm32::Config::default();
    cfg.rcc.hse = Some(Hse { freq: Hertz(25_000_000), mode: HseMode::Oscillator });
    cfg.rcc.pll_src = PllSource::HSE;
    cfg.rcc.pll = Some(Pll {
        prediv: PllPreDiv::DIV25,
        mul: PllMul::MUL200,
        divp: Some(PllPDiv::DIV2),
        divq: Some(PllQDiv::DIV4),
        divr: None,
    });
    cfg.rcc.sys = Sysclk::PLL1_P;
    cfg.rcc.ahb_pre = AHBPrescaler::DIV1;
    cfg.rcc.apb1_pre = APBPrescaler::DIV2; // PCLK1 50 МГц — на цій шині USART2
    cfg.rcc.apb2_pre = APBPrescaler::DIV1;
    let p = embassy_stm32::init(cfg);

    let led = Output::new(p.PC13, Level::High, Speed::Low); // High = LED вимкнено
    let mut key = ExtiInput::new(p.PA0, p.EXTI0, Pull::Up, Irqs); // KEY замикає на GND

    let mut ucfg = usart::Config::default(); // 8N1 за замовчуванням
    ucfg.baudrate = BAUD;
    // Кільцеві буфери в RAM: у самого USART F411 лише 1-байтовий регістр даних, FIFO немає
    static mut TX_BUF: [u8; 16] = [0; 16];
    static mut RX_BUF: [u8; 64] = [0; 64];
    #[allow(static_mut_refs)] // єдине місце, де беремо ці буфери: до запуску задач, один раз
    let (tx_buf, rx_buf) = unsafe { (&mut TX_BUF, &mut RX_BUF) };
    //                         периферія  RX PA3   TX PA2
    let uart = BufferedUart::new(p.USART2, p.PA3, p.PA2, tx_buf, rx_buf, Irqs, ucfg).unwrap();
    let (mut tx, rx) = uart.split();
    spawner.spawn(rx_task(rx, led).unwrap());

    info!("USART2 {} 8N1: PA2 TX -> GPIO18, PA3 RX <- GPIO17. Кнопка PA0, LED PC13", BAUD);
    let mut presses = 0u32;
    loop {
        key.wait_for_falling_edge().await; // спимо до натискання: EXTI будить задачу
        Timer::after_millis(30).await; // антибрязкіт: через 30 мс кнопка має бути ще натиснута
        if key.is_low() {
            tx.write_all(&[CMD_TOGGLE]).await.unwrap();
            presses += 1;
            info!("KEY #{} -> TX 'T' на ESP32-S3", presses);
            key.wait_for_high().await; // чекаємо відпускання, щоб утримання не слало повтори
            Timer::after_millis(30).await; // брязкіт відпускання теж пропускаємо
        }
    }
}
