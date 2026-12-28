/********************************** (C) COPYRIGHT *******************************
* File Name          : main.c
* Description        : 多通道监测与记录终端，主循环状态机（自研）
*
* 第 1 步可验证版本：ADC 双通道 + 1 ms 时基周期采样 + 自定义协议帧收发。
* 后续步骤再叠加 PWM 软启动、Flash 记录、参数掉电保护与告警回差。
*
* 调度方式：裸机前后台。中断只收串口字节和累加毫秒计数，所有协议解析、
* 命令执行、采样与上报都在主循环轮询完成，命令应答不被中断阻塞。
*********************************************************************************/
#include "debug.h"
#include "app_config.h"
#include "protocol.h"
#include "uart_io.h"
#include "timebase.h"
#include "adc_sampler.h"

static uint8_t g_tx[FRAME_MAX_LEN];

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void send_ack(uint8_t seq, uint8_t orig_cmd, uint8_t status)
{
    uint8_t p[2];
    uint16_t n;
    p[0] = orig_cmd;
    p[1] = status;
    n = proto_build(g_tx, CMD_ACK, seq, p, 2);
    uart_send(g_tx, n);
}

static void send_nak(uint8_t seq, uint8_t err)
{
    uint16_t n = proto_build(g_tx, CMD_NAK, seq, &err, 1);
    uart_send(g_tx, n);
}

/*********************************************************************
 * @fn      send_report
 * @brief   实时数据上报（CMD=0x02），PAYLOAD 定长 21 字节，小端
 */
static void send_report(const sample_t *s)
{
    uint8_t  p[21];
    uint16_t n;

    put_u32(p,      s->seq);
    put_u32(p + 4,  s->timestamp_ms);
    put_u16(p + 8,  s->temp_raw);
    put_u16(p + 10, s->vref_raw);
    put_u16(p + 12, (uint16_t)s->temp_0p1c);
    put_u16(p + 14, s->vref_mv);
    put_u16(p + 16, s->period_ms);
    p[18] = s->sys_state;
    p[19] = (uint8_t)uart_get_bad_frame_count();
    p[20] = (uint8_t)uart_get_overflow_count();

    n = proto_build(g_tx, CMD_REPORT, 0, p, 21);
    uart_send(g_tx, n);
}

/*********************************************************************
 * @fn      handle_cmd
 * @brief   命令分发。非法帧在 uart_feed 阶段已被拦截，不会进到这里
 */
static void handle_cmd(const proto_frame_t *f)
{
    uint32_t ms;

    switch(f->cmd)
    {
        case CMD_VERSION:
        {
            /* 版本 + 编译日期，便于报告与现场核对固件 */
            uint8_t p[32];
            const char *v = FW_VERSION_STR " " FW_BUILD_DATE;
            uint8_t i = 0;
            while(v[i] && i < 31) { p[i] = (uint8_t)v[i]; i++; }
            p[i] = 0;
            {
                uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, p, (uint8_t)(i + 1));
                uart_send(g_tx, n);
            }
            break;
        }

        case CMD_SET_PERIOD:
            if(f->len != 4) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            ms = get_u32(f->payload);
            if(ms < SAMPLE_PERIOD_MIN_MS || ms > SAMPLE_PERIOD_MAX_MS)
            {
                send_nak(f->seq, ERR_PARAM_RANGE);
                break;
            }
            adc_sampler_set_period(ms);
            /* 回带生效后的实际周期，便于上位机核对 */
            {
                uint8_t p[4];
                put_u32(p, adc_sampler_get_period());
                {
                    uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, p, 4);
                    uart_send(g_tx, n);
                }
            }
            break;

        default:
            send_nak(f->seq, ERR_CMD_UNSUPPORTED);
            break;
    }
}

int main(void)
{
    proto_frame_t f;
    uint8_t err;
    sample_t s;
    int r;

    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
    SystemCoreClockUpdate();
    Delay_Init();

    uart_io_init();       /* USART1 PA9/PA10，115200-8-N-1，RXNE 中断 */
    timebase_init();      /* TIM3 1 ms 时基 */
    adc_sampler_init();   /* 片内温度传感器 + 内部基准电压 */

    /* 启动横幅仅用于确认串口连通；上位机按 0xAA55 帧头对齐会忽略普通文本 */
    printf("CH32V307 Monitor Terminal v%s  %s %s\r\n",
           FW_VERSION_STR, FW_BUILD_DATE, FW_BUILD_TIME);
    printf("UART1 115200, ADC ch16/ch17, period=%ums, cal=%d\r\n",
           (unsigned int)adc_sampler_get_period(), (int)adc_sampler_get_cal());

    while(1)
    {
        r = uart_feed(&f, &err);
        if(r == 1)
        {
            handle_cmd(&f);
        }
        else if(r == -1)
        {
            /* 差错帧一律丢弃，只回 NAK 带错误码，不执行命令 */
            send_nak(0, err);
        }

        if(adc_sampler_poll(&s))
        {
            send_report(&s);
        }
    }
}
