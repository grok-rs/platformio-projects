/* Модуль 4, урок 4.1, ДЗ: друга половина — STM32F411CEU6 Black Pill, HAL (так виглядає код зі STM32CubeIDE).
 * Кнопка KEY (PA0) → байт 'T' по USART2 → ESP32-S3 перемикає свій LED (GPIO15).
 * Байт 'T' від ESP32-S3 → перемикаємо свій LED (PC13).
 * Що в CubeIDE лежить у кількох файлах (main.c, stm32f4xx_it.c, stm32f4xx_hal_msp.c), тут в одному. */
#include "stm32f4xx_hal.h"

#define LED_Pin        GPIO_PIN_13  // PC13: синій LED на платі, вмикається НУЛЕМ (active-low)
#define LED_GPIO_Port  GPIOC
#define KEY_Pin        GPIO_PIN_0   // PA0: кнопка KEY на платі, замикає на GND → внутрішня підтяжка вгору
#define KEY_GPIO_Port  GPIOA
#define BAUD           9600         // так само, як BAUD в ESP32-S3; потім 115200 на ОБОХ платах
#define CMD_TOGGLE     'T'          // протокол: один байт, «перемкни світлодіод»
#define DEBOUNCE_MS    30           // рівень кнопки має протриматися 30 мс

UART_HandleTypeDef huart2;
static uint8_t rx_byte;  // глобальний: сюди HAL кладе прийнятий байт уже ПІСЛЯ виходу з функції, що запустила прийом

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
void Error_Handler(void);

int main(void) {
    HAL_Init();            // SysTick 1 мс, групи пріоритетів NVIC
    SystemClock_Config();  // 25 МГц HSE → PLL → 100 МГц
    MX_GPIO_Init();
    MX_USART2_UART_Init();

    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);  // чекати 1 байт у перериванні; далі перезапуск у callback

    uint8_t last_read = 1, stable = 1;  // відпущена кнопка = 1
    uint32_t last_change = 0;
    while (1) {
        uint8_t r = HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_SET;
        if (r != last_read) {
            last_read = r;
            last_change = HAL_GetTick();  // відскок — відлік заново
        }
        if (HAL_GetTick() - last_change >= DEBOUNCE_MS && r != stable) {
            stable = r;
            if (stable == 0) {  // натиснули
                uint8_t cmd = CMD_TOGGLE;
                HAL_UART_Transmit(&huart2, &cmd, 1, 10);  // блокуюче, але 1 байт на 9600 — це ≈1 мс
            }
        }
    }
}

/* Прийом завершено: 1 байт лежить у rx_byte. Викликається з USART2_IRQHandler → HAL_UART_IRQHandler. */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART2) {
        if (rx_byte == CMD_TOGGLE) HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
        HAL_UART_Receive_IT(&huart2, &rx_byte, 1);  // без цього рядка прийде лише перший байт
    }
}

/* Помилка прийому (переповнення ORE, шум, кадр): HAL зупинив прийом — запускаємо знову. */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART2) HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

/* 25 МГц / PLLM 25 = 1 МГц; × PLLN 200 = 200 МГц; / PLLP 2 = 100 МГц SYSCLK. APB1 ≤ 50 МГц, тому /2. */
void SystemClock_Config(void) {
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);  // 100 МГц лише в Scale 1

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 25;
    RCC_OscInitStruct.PLL.PLLN = 200;
    RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ = 4;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) Error_Handler();

    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;   // HCLK 100 МГц
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;    // PCLK1 50 МГц — на цій шині USART2
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;    // PCLK2 100 МГц
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK) Error_Handler();  // 3 такти очікування flash на 100 МГц
}

static void MX_USART2_UART_Init(void) {
    huart2.Instance = USART2;
    huart2.Init.BaudRate = BAUD;  // BRR = 50 МГц / (16 × 9600) ≈ 325,5
    huart2.Init.WordLength = UART_WORDLENGTH_8B;  // 8N1, як на ESP32-S3
    huart2.Init.StopBits = UART_STOPBITS_1;
    huart2.Init.Parity = UART_PARITY_NONE;
    huart2.Init.Mode = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart2) != HAL_OK) Error_Handler();  // викличе HAL_UART_MspInit нижче
}

/* Те, що CubeIDE кладе в stm32f4xx_hal_msp.c: такти, піни й переривання USART2. */
void HAL_UART_MspInit(UART_HandleTypeDef *huart) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    if (huart->Instance == USART2) {
        __HAL_RCC_USART2_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        GPIO_InitStruct.Pin = GPIO_PIN_2 | GPIO_PIN_3;  // PA2 = USART2_TX, PA3 = USART2_RX
        GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull = GPIO_PULLUP;  // RX без дроту не «плаває» і не ловить сміття (CubeMX ставить NOPULL)
        GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
        HAL_NVIC_SetPriority(USART2_IRQn, 0, 0);
        HAL_NVIC_EnableIRQ(USART2_IRQn);
    }
}

static void MX_GPIO_Init(void) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_SET);  // 1 = LED вимкнено
    GPIO_InitStruct.Pin = LED_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_GPIO_Port, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = KEY_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP;  // натиснута = 0
    HAL_GPIO_Init(KEY_GPIO_Port, &GPIO_InitStruct);
}

/* Обробники переривань (у CubeIDE — stm32f4xx_it.c). Імена мусять збігатися з таблицею векторів. */
void SysTick_Handler(void) { HAL_IncTick(); }  // без цього HAL_GetTick() стоїть на місці
void USART2_IRQHandler(void) { HAL_UART_IRQHandler(&huart2); }

void Error_Handler(void) {
    __disable_irq();
    while (1) {
    }
}
