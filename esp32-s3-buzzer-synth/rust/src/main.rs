//! Модуль 3, урок 3.4, ДЗ — те саме, що cpp/src/main.c, але Rust поверх ESP-IDF.
//! Пасивний зумер на GPIO15 (через ключ BC547).
//! Завдання 1: неблокувальний програвач. Звук — ШІМ від LEDC, крок — сталий тік 50 мс від esp_timer.
//!             Своєї задачі FreeRTOS і жодного delay немає: main усе налаштовує і виходить.
//! Завдання 2: синтезатор. Мелодії записані літерами нот, програвач грає їх по черзі, по колу.

use std::time::Duration;

use esp_idf_svc::hal::{
    ledc::{LedcDriver, LedcTimerDriver, LowSpeed, config::Resolution, config::TimerConfig},
    peripherals::Peripherals,
    units::Hertz,
};
use esp_idf_svc::sys::EspError;
use esp_idf_svc::timer::EspTaskTimerService;

const TICK_MS: u64 = 50; // крок програвача
const BEAT_TICKS: u32 = 6; // одна доля = 6 тіків = 300 мс; останній тік кожної ноти — тиша
const GAP_TICKS: u32 = 20; // 1 с тиші перед кожною мелодією
const DEF_OCTAVE: u32 = 4; // октава нот без цифри: C = C4 = 262 Гц
const DUTY_ON: u32 = 512; // 50 % з 1024 (10 біт): меандр, найгучніше для пасивного зумера

// Запис мелодії: C D E F G A B — нота на одну долю; # після літери — дієз (F#);
// цифра 3…7 — октава (C5); кожен «-» — ще одна доля; _ — пауза; пробіли й | — лише для очей.
const SONGS: [(&str, &str); 7] = [
    ("Baby Shark", "C D E- | C D E- | C D E--"),
    ("Jingle Bells", "E E E- | E E E- | E G C D | E---"),
    ("We Will Rock You", "C C D_ | C C D_ | C C D E-"),
    ("Twinkle Twinkle", "C C G G | A A G- | F F E E | D D C-"),
    ("Twinkle (спрощено)", "C C D D | E E D-"),
    ("Old MacDonald", "G G G D | E E D- | B B A A | G---"),
    ("Old MacDonald (спрощено)", "C C C D | E E D-"),
];

// Частоти 4-ї октави, Гц: C C# D D# E F F# G G# A A# B. Сусідні відрізняються в 2^(1/12) ≈ 1,0595 раза.
const NOTE4: [u32; 12] = [262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494];
const SEMI: [u32; 7] = [9, 11, 0, 2, 4, 5, 7]; // півтонів від C для літер A B C D E F G

fn buzzer(timer: &mut LedcTimerDriver<'_, LowSpeed>, ch: &mut LedcDriver<'_>, hz: u32) -> Result<(), EspError> {
    // 0 — тиша
    if hz > 0 {
        timer.set_frequency(Hertz(hz))?;
    }
    ch.set_duty(if hz > 0 { DUTY_ON } else { 0 }) // set_duty сама викликає ledc_update_duty()
}

fn main() -> Result<(), EspError> {
    esp_idf_svc::sys::link_patches();
    let p = Peripherals::take()?;

    // Таймер LEDC: 10 біт; частоту на кожній ноті міняє set_frequency(). 80 МГц / 1024 / 1024 ≈ 76 Гц —
    // нижче цього дільник уже не дотягне, тому октави лише 3…7 (C3 = 131 Гц).
    let config = TimerConfig::new().frequency(Hertz(440)).resolution(Resolution::Bits10);
    let mut timer = LedcTimerDriver::new(p.ledc.timer0, &config)?;
    let mut ch = LedcDriver::new(p.ledc.channel0, &timer, p.pins.gpio15)?;
    ch.set_duty(0)?; // поки тиша

    let mut song = SONGS.len() - 1; // номер мелодії, що грає: перша «наступна» буде 0
    let mut notes: &[u8] = b""; // запис мелодії і позиція в ньому
    let mut pos = 0;
    let mut left = 40; // тіків до наступної події; перші 2 с тиші — монітор встигає під'єднатися

    // Кожні TICK_MS у задачі esp_timer. Нічого не чекає: або рахує тік, або бере наступну ноту.
    let on_tick = move || {
        left -= 1;
        if left > 0 {
            if left == 1 {
                buzzer(&mut timer, &mut ch, 0).unwrap(); // останній тік — тиша: «C C» — дві ноти, а не одна довга
            }
            return;
        }
        let at = |i: usize| notes.get(i).copied().unwrap_or(0); // 0 — кінець запису, як '\0' у C
        loop {
            let c = at(pos);
            if c == 0 {
                // мелодія скінчилась: беремо наступну і мовчимо GAP_TICKS
                song = (song + 1) % SONGS.len();
                let (name, text) = SONGS[song];
                (notes, pos) = (text.as_bytes(), 0);
                println!("\n== {}/{} {name}: {text}", song + 1, SONGS.len());
                left = GAP_TICKS;
                return;
            }
            pos += 1;
            if c != b'_' && !(b'A'..=b'G').contains(&c) {
                continue; // пробіл, | і незнайомі символи пропускаємо
            }

            let (mut sharp, mut oct, mut beats) = (false, DEF_OCTAVE, 1);
            if c != b'_' && at(pos) == b'#' {
                sharp = true;
                pos += 1;
            }
            if c != b'_' && (b'3'..=b'7').contains(&at(pos)) {
                oct = u32::from(at(pos) - b'0');
                pos += 1;
            }
            while at(pos) == b'-' {
                beats += 1;
                pos += 1;
            }
            left = beats * BEAT_TICKS;

            if c == b'_' {
                buzzer(&mut timer, &mut ch, 0).unwrap();
                println!("  пауза         ×{beats}");
            } else {
                let n = oct * 12 + SEMI[usize::from(c - b'A')] + u32::from(sharp); // номер ноти від C0
                let k = n / 12; // кожна октава вище 4-ї — ×2, нижче — ÷2
                let hz = if k >= 4 { NOTE4[(n % 12) as usize] << (k - 4) } else { NOTE4[(n % 12) as usize] >> (4 - k) };
                buzzer(&mut timer, &mut ch, hz).unwrap();
                let name = format!("{}{}{oct}", c as char, if sharp { "#" } else { "" });
                println!("  {name:<4} {hz:4} Гц  ×{beats}");
            }
            return;
        }
    };

    // Програвний таймер: колбек у задачі esp_timer (не в перериванні, тож println! можна)
    let player = EspTaskTimerService::new()?.timer(on_tick)?;
    player.every(Duration::from_millis(TICK_MS))?;

    println!(
        "Зумер GPIO15, LEDC 10 біт, тік {TICK_MS} мс, доля {} мс, мелодій: {}",
        TICK_MS * u64::from(BEAT_TICKS),
        SONGS.len()
    );
    // main виходить, і її задача зникає. Таймер мусить жити далі: забуваємо його, щоб Drop не зупинив.
    std::mem::forget(player);
    Ok(())
}
