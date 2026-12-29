/********************************** (C) COPYRIGHT *******************************
* File Name          : uart_io.c
* Description        : USART1 中断接收 + 轮询发送 + 帧对齐（自研）
*
* 设计要点：串口中断只收字节进环形缓冲、不解析协议；帧对齐与 CRC 校验放在
* 主循环里做，保证命令应答时延（NFR-1）可控、错误帧不会被中断上下文误执行。
*********************************************************************************/
#include "uart_io.h"

#define RX_BUF_SIZE   256u    /* 2 的幂，用掩码取模 */

static volatile uint8_t  g_rx_buf[RX_BUF_SIZE];
static volatile uint16_t g_rx_w = 0;
static volatile uint16_t g_rx_r = 0;
static volatile uint32_t g_overflow = 0;
static volatile uint32_t g_bad_frame = 0;

/* 帧对齐用的线性暂存区，只在主循环访问 */
static uint8_t  g_line[FRAME_MAX_LEN];
static uint16_t g_line_len = 0;

void USART1_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));

/*********************************************************************
 * @fn      USART1_IRQHandler
 * @brief   RXNE 中断：只做字节入队，不做协议解析
 */
void USART1_IRQHandler(void)
{
    uint16_t next;
    uint8_t  b;

    if(USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
    {
        b = (uint8_t)USART_ReceiveData(USART1);
        next = (uint16_t)((g_rx_w + 1) & (RX_BUF_SIZE - 1));
        if(next != g_rx_r)
        {
            g_rx_buf[g_rx_w] = b;
            g_rx_w = next;
        }
        else
        {
            g_overflow++;       /* 缓冲满，丢最旧策略改为丢新字节并计数 */
        }
    }
}

/*********************************************************************
 * @fn      uart_io_init
 * @brief   初始化 USART1：PA9(TX) / PA10(RX)，115200-8-N-1，收发均使能
 */
void uart_io_init(void)
{
    GPIO_InitTypeDef  gpio;
    USART_InitTypeDef usart;
    NVIC_InitTypeDef  nvic;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1 | RCC_APB2Periph_GPIOA, ENABLE);

    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin   = GPIO_Pin_10;
    gpio.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    usart.USART_BaudRate            = PROTO_BAUD;
    usart.USART_WordLength          = USART_WordLength_8b;
    usart.USART_StopBits            = USART_StopBits_1;
    usart.USART_Parity              = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &usart);

    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

    nvic.NVIC_IRQChannel                   = USART1_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 1;
    nvic.NVIC_IRQChannelSubPriority        = 1;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    USART_Cmd(USART1, ENABLE);
}

/*********************************************************************
 * @fn      uart_send
 * @brief   轮询发送（与 printf 的 _write 同一套 TC 标志，不并发使用）
 */
void uart_send(const uint8_t *buf, uint16_t n)
{
    uint16_t i;

    /* 先写 DR 再等 TC：不依赖复位后 TC 标志的初始值，避免冷启动首字节死等 */
    for(i = 0; i < n; i++)
    {
        USART_SendData(USART1, buf[i]);
        while(USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET);
    }
}

static int uart_pop(uint8_t *b)
{
    if(g_rx_r == g_rx_w) return 0;
    *b = g_rx_buf[g_rx_r];
    g_rx_r = (uint16_t)((g_rx_r + 1) & (RX_BUF_SIZE - 1));
    return 1;
}

int uart_feed(proto_frame_t *out, uint8_t *err)
{
    uint8_t  b;
    uint16_t need;
    int      r;

    while(uart_pop(&b))
    {
        /* 帧头对齐：只在行首接受 0xAA，第二字节必须是 0x55 */
        if(g_line_len == 0)
        {
            if(b != FRAME_HEAD_0) { g_bad_frame++; continue; }
            g_line[g_line_len++] = b;
            continue;
        }
        if(g_line_len == 1)
        {
            if(b != FRAME_HEAD_1)
            {
                g_line_len = 0;
                g_bad_frame++;
                continue;
            }
            g_line[g_line_len++] = b;
            continue;
        }

        g_line[g_line_len++] = b;

        /* LEN 已收到，先判越界，避免无限等待 */
        if(g_line_len >= 4 && g_line[3] > PAYLOAD_MAX)
        {
            g_line_len = 0;
            if(err) *err = ERR_LEN_OVERFLOW;
            return -1;
        }

        need = (uint16_t)(FRAME_FIXED_LEN + (g_line_len >= 4 ? g_line[3] : 0));
        if(g_line_len >= 4 && g_line_len >= need)
        {
            r = proto_parse(g_line, g_line_len, out, err);
            g_line_len = 0;             /* 无论合法与否，本候选帧已消费完 */
            if(r != 0) return r;
        }

        if(g_line_len >= FRAME_MAX_LEN) g_line_len = 0;
    }
    return 0;
}

uint32_t uart_get_bad_frame_count(void) { return g_bad_frame; }
uint32_t uart_get_overflow_count(void) { return g_overflow; }
