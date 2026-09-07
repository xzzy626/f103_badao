#include "bsp_esp8266.h"
#include "stm32f1xx_hal.h"
#include "main.h"            /* ESP_EN_Pin / ESP_RST_Pin 等引脚定义(CubeMX 生成) */
#include "cmsis_os2.h"       /* FreeRTOS CMSIS-RTOS v2 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

extern UART_HandleTypeDef huart3;   /* CubeMX 生成(usart.c);ESP 用 USART3 */

#define ESP_RX_RING_SIZE  2048
#define ESP_DMA_BUF_SIZE  256

static uint8_t  s_dma_rx[ESP_DMA_BUF_SIZE];      /* DMA 一次接收缓冲 */
static uint8_t  s_rx[ESP_RX_RING_SIZE];          /* 软件环形缓冲 */
static volatile uint16_t s_rx_head, s_rx_tail;
static osSemaphoreId_t s_tx_sem;   /* TX-DMA 完成信号量 */
static osMutexId_t s_at_mutex;                   /* 串行化 AT 访问 */

/* ---- 环形缓冲 ---- */
static void rx_push(const uint8_t * d, uint16_t n)
{
    for (uint16_t i = 0; i < n; i++) {
        s_rx[s_rx_head] = d[i];
        s_rx_head = (uint16_t)((s_rx_head + 1) % ESP_RX_RING_SIZE);
        if (s_rx_head == s_rx_tail)             /* 满，丢最旧 */
            s_rx_tail = (uint16_t)((s_rx_tail + 1) % ESP_RX_RING_SIZE);
    }
}
static int rx_getc(void)
{
    if (s_rx_head == s_rx_tail) return -1;
    int c = s_rx[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1) % ESP_RX_RING_SIZE);
    return c;
}

/* UART 空闲/完成事件回调（HAL 在 DMA 收到一段或空闲时调） */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef * huart, uint16_t size)
{
    if (huart == &huart3) {
        rx_push(s_dma_rx, size);
        HAL_UARTEx_ReceiveToIdle_DMA(&huart3, s_dma_rx, ESP_DMA_BUF_SIZE);  /* 继续 */
    }
}

static void uart_tx(const char * s)
{
    HAL_UART_Transmit_DMA(&huart3, (uint8_t *)s, (uint16_t)strlen(s));  /* DMA 发送 */
    osSemaphoreAcquire(s_tx_sem, 1000);                                  /* 等 DMA 发完 */
}

/* ---- 核心：发 AT 并等响应 ---- */
int bsp_esp8266_send_at(const char * cmd, const char * expect,
                        char * resp_buf, size_t resp_size, uint32_t timeout_ms)
{
    if (s_at_mutex) osMutexAcquire(s_at_mutex, osWaitForever);
    if (resp_buf && resp_size) resp_buf[0] = '\0';
    size_t resp_len = 0;

    s_rx_tail = s_rx_head;                       /* 清掉上次残留 */

    char tx[160];
    snprintf(tx, sizeof(tx), "%s\r\n", cmd);
    uart_tx(tx);

    const char * want = expect ? expect : "OK";
    uint32_t end = HAL_GetTick() + timeout_ms;
    char line[256];
    int  line_len = 0, result = -1;

    while ((int32_t)(end - HAL_GetTick()) > 0) {
        int c = rx_getc();
        if (c < 0) { osDelay(2); continue; }     /* 没数据，让出 CPU */

        if (resp_buf && resp_len + 1 < resp_size) resp_buf[resp_len++] = (char)c;

        if (c == '\n') {                         /* 一行结束 */
            line[line_len] = '\0';
            if (strstr(line, "ERROR") || strstr(line, "FAIL")) { result = -1; break; }
            if (strstr(line, want))               { result =  0; break; }
            line_len = 0;
        } else if (c != '\r' && line_len < (int)sizeof(line) - 1) {
            line[line_len++] = (char)c;
        }
    }
    if (resp_buf && resp_len < resp_size) resp_buf[resp_len] = '\0';
    if (s_at_mutex) osMutexRelease(s_at_mutex);
    return result;
}

int bsp_esp8266_send_raw(const uint8_t * data, size_t len)
{
    HAL_UART_Transmit_DMA(&huart3, (uint8_t *)data, (uint16_t)len);   /* DMA 发 HTTP 请求体 */
    return osSemaphoreAcquire(s_tx_sem, 2000) == osOK ? 0 : -1;        /* 等发完，超时报错 */
}

/* ---- 收 "+IPD,len:data" 数据包 ---- */
int bsp_esp8266_wait_ipd(uint8_t * out, size_t out_size, uint32_t timeout_ms)
{
    uint32_t end = HAL_GetTick() + timeout_ms;
    char hdr[32]; int hlen = 0;
    int body_len = 0, got = 0, st = 0;   /* st=0 找头, st=1 收体 */

    while ((int32_t)(end - HAL_GetTick()) > 0) {
        int c = rx_getc();
        if (c < 0) { osDelay(2); continue; }

        if (st == 0) {                         /* 累积到 ':' */
            if (c == ':') {
                hdr[hlen] = '\0';
                char * ipd   = strstr(hdr, "+IPD");
                char * comma = ipd ? strchr(ipd, ',') : NULL;
                body_len = comma ? atoi(comma + 1) : 0;
                if (body_len > 0) st = 1;
                else hlen = 0;                  /* 不是 IPD，继续找 */
            } else if (hlen < (int)sizeof(hdr) - 1) {
                hdr[hlen++] = (char)c;
            }
        } else {                               /* 收 body */
            if (got < (int)out_size) out[got] = (uint8_t)c;
            got++;
            if (got >= body_len) return got < (int)out_size ? got : (int)out_size;
        }
    }
    return -1;
}

/* ---- 上电初始化 ---- */
/* USART2 TX-DMA 发送完成中断回调（HAL 在 DMA 发完最后字节时调） */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef * huart)
{
    if (huart == &huart3 && s_tx_sem) osSemaphoreRelease(s_tx_sem);
}

int bsp_esp8266_init(void)
{
    s_at_mutex = osMutexNew(NULL);
    s_tx_sem   = osSemaphoreNew(1, 0, NULL);   /* 二值信号量，初始 0 */
    HAL_UARTEx_ReceiveToIdle_DMA(&huart3, s_dma_rx, ESP_DMA_BUF_SIZE);  /* 启动接收 */

    /* 硬件复位（ESP_RST 由 CubeMX 配，见 3.3h；ESP_EN 拉高使能模块） */
    HAL_GPIO_WritePin(ESP_EN_GPIO_Port, ESP_EN_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(ESP_RST_GPIO_Port, ESP_RST_Pin, GPIO_PIN_RESET);
    osDelay(100);
    HAL_GPIO_WritePin(ESP_RST_GPIO_Port, ESP_RST_Pin, GPIO_PIN_SET);
    osDelay(1000);

    for (int i = 0; i < 5; i++) {               /* 模块启动慢，重试连通 */
        if (bsp_esp8266_send_at("AT", "OK", NULL, 0, 1000) == 0) {
            bsp_esp8266_send_at("ATE0",        "OK", NULL, 0, 500);  /* 关回显 */
            bsp_esp8266_send_at("AT+CWMODE=1", "OK", NULL, 0, 500);  /* Station 模式 */
            return 0;
        }
        osDelay(500);
    }
    return -1;
}
