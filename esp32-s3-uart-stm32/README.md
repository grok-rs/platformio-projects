# ESP32-S3 ↔ STM32 Black Pill по UART — Модуль 4, урок 4.1 (ДЗ)

Дві плати, три дроти. Кнопка на ESP32-S3 шле байт `'T'` по UART, і STM32F411 Black Pill перемикає свій синій LED (PC13).
Кнопка KEY на Black Pill шле `'T'` назад, і ESP32-S3 перемикає свій LED (GPIO15). Теорія, конструктор кадру, модель
відліків приймача й буфера — на [сторінці уроку 4.1](https://grok-rs.github.io/platformio-projects/lessons/4-1/).

| Папка | Плата | Мова, фреймворк |
|---|---|---|
| [`cpp/`](cpp/) | ESP32-S3 | C, ESP-IDF 6.1 (PlatformIO, `framework = espidf`) |
| [`rust/`](rust/) | ESP32-S3 | Rust, esp-idf-svc 0.53 (`UartDriver`), ESP-IDF 5.5 |
| [`stm32/`](stm32/) | STM32F411CEU6 Black Pill | C, STM32Cube HAL (PlatformIO, `platform = ststm32`, `framework = stm32cube`) — так виглядає код зі STM32CubeIDE |
| [`stm32-rust/`](stm32-rust/) | STM32F411CEU6 Black Pill | Rust, Embassy (`embassy-stm32` 0.6), `no_std`, лог через defmt + probe-rs |

```bash
cd esp32-s3-uart-stm32/cpp        && pio run -t upload && pio device monitor            # ESP32-S3, C
cd esp32-s3-uart-stm32/rust       && source ~/export-esp.sh && cargo run --release      # ESP32-S3, Rust
cd esp32-s3-uart-stm32/stm32      && pio run -t upload                                  # Black Pill, C (ST-Link)
cd esp32-s3-uart-stm32/stm32-rust && cargo run --release                                # Black Pill, Rust (probe-rs)
```

> **Статус.** Усі чотири прошивки зібрано без попереджень (2026-12-06): `pio run` для `cpp/` і `stm32/`,
> `cargo build --release` для `rust/` (тулчейн `esp`) і `stm32-rust/` (стабільний Rust, ціль `thumbv7em-none-eabihf`).
> **На платах не запускали**: логи нижче — очікувані, а не записані.

## Схема

![Принципова схема](docs/schematic.png)

![Монтаж на макетній платі](docs/breadboard.png)

Обидві картинки — експорт розділу 08 сторінки уроку (`docs/tools/export.sh`), тож README і сайт показують ту саму
збірку. Те саме текстом:

```
ESP32-S3                          Black Pill (USART2)
GPIO17 (TX UART1)  ───────────►   PA3 (USART2_RX)
GPIO18 (RX UART1)  ◄───────────   PA2 (USART2_TX)
GND                ────────────   G
GPIO15 ── 220 Ом ── LED ── GND    PC13 — синій LED на платі (вмикається нулем)
GPIO21 ── кнопка ── GND           PA0  — кнопка KEY на платі (на GND)
```

**Увага: перехрест.** TX однієї плати — на RX іншої. У тексті LMS у списку з'єднань PA2 і PA3 переставлені
(«GPIO17 → PA2 (USART2 RX)»), але PA2 — це USART2_**TX**, PA3 — USART2_**RX** (даташит STM32F411, Table 8 і Table 9, AF7).
З'єднання за LMS дає «TX на TX», і обмін мовчить.

Кожна плата живиться від свого USB-C. Землю з'єднуємо обов'язково, лінії 3V3 і 5V — ні. Обидві плати 3,3-вольтові,
тож перетворювач рівнів не потрібен.

| Деталь | Шт. |
|---|---|
| YD-ESP32-S3 (N16R8), кабель USB-C у порт **USB** | 1 |
| STM32F411CEU6 Black Pill (WeAct), кабель USB-C | 1 |
| ST-Link V2 (або прошивка через USB у режимі DFU) | 1 |
| червоний LED, резистор 220 Ом, тактова кнопка | по 1 |
| макетка, дроти; три дроти «тато–мама» між платами | — |
| бажано логічний аналізатор: CH1 на GPIO17, CH2 на GPIO18, GND | — |

Розпіновку Black Pill звірте з написами на своїй платі (на малюнку WeAct V2/V3).

## Протокол і як це працює

Один байт: `'T'` (0x54) — «перемкни свій світлодіод». 9600 бод, 8N1 (8 біт, без парності, 1 стоп-біт): на лінії
`0 | 0 0 1 0 1 0 1 0 | 1` — старт, біти даних молодшим уперед, стоп; кадр ≈ 1,04 мс.

**ESP32-S3** (`cpp/src/main.c`): `uart_driver_install(UART_NUM_1, 256, 0, …)` — кільцевий буфер RX 256 Б у RAM
(більший за апаратне FIFO 128 Б, інакше драйвер поверне помилку), `uart_param_config()` (9600 8N1, без RTS/CTS),
`uart_set_pin(UART_NUM_1, 17, 18, …)`. У циклі `uart_read_bytes(…, pdMS_TO_TICKS(10))` чекає байт до 10 мс — це
заодно й темп циклу; кнопка з антибрязкотом 30 мс (як в `esp32-s3-led-button`), на натискання — `uart_write_bytes()`.

**STM32** (`stm32/src/main.c`): `HAL_Init()`, `SystemClock_Config()` (HSE 25 МГц / 25 × 200 / 2 = 100 МГц,
APB1 50 МГц, flash 3 такти очікування), `MX_GPIO_Init()` (PC13 вихід, PA0 вхід з підтяжкою), `MX_USART2_UART_Init()`
(9600 8N1; BRR = 50 МГц / (16 × 9600) ≈ 325,5). Прийом — `HAL_UART_Receive_IT(&huart2, &rx_byte, 1)`; HAL приймає один
байт, викликає `HAL_UART_RxCpltCallback()` і **зупиняється**, тому callback перемикає LED і запускає прийом знову.
`HAL_UART_ErrorCallback()` теж перезапускає прийом (після переповнення ORE HAL його зупиняє). `rx_byte` глобальний:
переривання пише в нього вже після виходу з функції, що запустила прийом. Кнопка KEY опитується в `while (1)` за
`HAL_GetTick()`. Обробники `SysTick_Handler` і `USART2_IRQHandler`, які CubeIDE кладе в `stm32f4xx_it.c`, тут у тому
самому `main.c`. `stm32f4xx_hal_conf.h` PlatformIO бере з шаблону HAL (усі модулі, `HSE_VALUE = 25000000`).

**Rust на Black Pill** (`stm32-rust/src/main.rs`): Embassy, `BufferedUart` на USART2 (кільцеві буфери в RAM, бо в
самого USART F411 FIFO немає), розділений на `tx` і `rx`; задача `rx_task` спить до байта і перемикає LED, а
`main` чекає на `ExtiInput::wait_for_falling_edge()` кнопки KEY. Лог — через defmt/RTT, його показує `probe-rs run`.
Потрібно: `rustup target add thumbv7em-none-eabihf`, `cargo install probe-rs-tools`. Папка має свій
`rust-toolchain.toml` (stable), бо корінь репозиторію вибирає тулчейн `esp`.

## Що побачите в моніторі ESP32-S3

Очікуваний вивід (не запис із плати):

```
UART1 9600 8N1: TX GPIO17 -> PA3, RX GPIO18 <- PA2. Кнопка GPIO21, LED GPIO15
BTN #1 -> TX 'T' (0x54) на STM32
RX 'T' (0x54) від STM32 -> LED ON
RX 'T' (0x54) від STM32 -> LED OFF
BTN #2 -> TX 'T' (0x54) на STM32
```

C- і Rust-версії ESP32-S3 друкують однаковий текст. HAL-версія STM32 нічого не друкує (її USART зайнятий зв'язком,
індикатор — LED); Embassy-версія друкує через ST-Link:

```
USART2 9600 8N1: PA2 TX -> GPIO18, PA3 RX <- GPIO17. Кнопка PA0, LED PC13
KEY #1 -> TX 'T' на ESP32-S3
RX 'T' від ESP32-S3 -> LED ON
```

## Перевірка і досліди

| Перевірка | Правильний результат | Плата |
|---|---|---|
| 5 натискань кнопки ESP32-S3 | LED Black Pill перемикається 5 разів, `BTN #1…#5` | не перевірено |
| 5 натискань KEY | LED ESP32-S3 перемикається 5 разів, 5 рядків `RX 'T'` | не перевірено |
| `BAUD 115200` лише на STM32 | нічого не перемикається; ESP32-S3 друкує `RX 0x?? — невідома команда` (модель на сторінці уроку дає 0xFF) | не перевірено |
| `BAUD 115200` на обох | знову працює | не перевірено |
| від'єднати GND | випадкові байти або тиша | не перевірено |
| GPIO17 на PA2 | тиша в обидва боки: TX на TX | не перевірено |

**Питання з уроку, коротко.**

1. *Чому TX на RX?* TX — вихід, RX — вхід; вихід мусить керувати входом іншої плати.
2. *Навіщо спільна GND?* Рівні 0/1 — напруги відносно землі; без спільної точки відліку приймач бачить шум.
3. *Скільки розбіжності витримає приймач?* Він синхронізується на спаді старт-біта і бере відліки посередині бітів;
   до стоп-біта 8N1 похибка набігає 9,5 разу, і відлік не має з'їхати більше ніж на пів біта: < 0,5 / 9,5 ≈ 5,3 %
   сумарно (≈ 4,6 % з урахуванням 16 відліків на біт). Практичне правило — до ≈ 2 % на кожну сторону. Кварци обох
   плат дають тисячні відсотка; проблема — лише різні `BAUD`.
4. *Де губляться байти?* В ESP32-S3 — коли переповниться FIFO 128 Б і кільцевий буфер драйвера; у STM32F411 FIFO
   немає — один регістр DR, тож приймаємо в перериванні (або DMA, урок 4.6).
5. *А з 5-вольтовим модулем?* ESP32-S3 5 В не витримує — подільник 10 кОм / 20 кОм (≈ 3,33 В) або перетворювач
   TXS0108E. У F411 PA2/PA3 — FT (до 5,5 В), але на F103 (Blue Pill) PA2/PA3 не FT.

Розширення: слати стан (`'1'` / `'0'`) замість «перемкни», щоб LED не розходились після втраченого байта; додати
підтвердження `'K'`; на ESP32-S3 перейти на чергу подій драйвера (`uart_driver_install(…, 10, &queue, 0)`).

## C ↔ Rust

| | C | Rust |
|---|---|---|
| ESP32-S3: UART | `uart_driver_install` + `uart_param_config` + `uart_set_pin` | `UartDriver::new(p.uart1, gpio17, gpio18, None, None, &Config::new().baudrate(Hertz(9600)))` — ті самі виклики всередині |
| ESP32-S3: прийом | `uart_read_bytes(…, pdMS_TO_TICKS(10))` | `link.read(&mut rx, TickType::new_millis(10).ticks())` |
| STM32: тактування | `SystemClock_Config()` з `RCC_OscInitTypeDef` | `embassy_stm32::Config` з `Pll { prediv: DIV25, mul: MUL200, divp: DIV2 }` |
| STM32: прийом | `HAL_UART_Receive_IT` + перезапуск у callback | `BufferedUart` + `rx.read(&mut buf).await` в окремій задачі |
| STM32: кнопка | опитування + `HAL_GetTick()` | `ExtiInput::wait_for_falling_edge().await` + `Timer::after_millis(30)` |
| STM32: лог | немає (USART зайнятий) | defmt через RTT і ST-Link |
