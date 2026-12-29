/********************************** (C) COPYRIGHT *******************************
* File Name          : main.c
* Description        : 多通道监测与记录终端，主循环状态机（自研）
*
* 完整链路：采集(ADC 双通道) -> 处理(滑动平均/校准) -> 控制(PWM 软启动)
*          -> 存储(Flash 循环记录 + 参数双备份) -> 通信(自定义串口协议)
*
* 调度方式：裸机前后台。中断只收串口字节和累加毫秒计数，所有协议解析、
* 命令执行、采样、记录与上报都在主循环轮询完成，命令应答不被中断阻塞。
*********************************************************************************/
#include "debug.h"
#include "app_config.h"
#include "protocol.h"
#include "uart_io.h"
#include "timebase.h"
#include "adc_sampler.h"
#include "param_store.h"
#include "pwm_out.h"
#include "alarm.h"
#include "record_store.h"

#define HIST_RSP_PREFIX   5u   /* CMD_HIST_PAGE PAYLOAD: 起始序号(4) + 条数(1) */

static uint8_t g_tx[FRAME_MAX_LEN];
static uint8_t g_param[PARAM_PAYLOAD_SIZE];
static uint8_t g_param_dirty;   /* 参数已变更、待落盘 */
static uint8_t g_binary_report; /* 周期二进制上报开关：0=仅文本行（默认，便于串口助手直读），
                                   1=收到上位机合法命令后自动开启，与文本行并行 */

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

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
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

/* 把当前内存参数应用到各模块（PWM 目标由 0x12 单独触发软启动） */
static void apply_params(void)
{
    adc_sampler_set_period(get_u32(g_param + P_OFF_PERIOD));
    adc_sampler_set_cal((int16_t)get_u16(g_param + P_OFF_CAL_TEMP),
                        (int16_t)get_u16(g_param + P_OFF_CAL_VREF));
    alarm_set_params(g_param[P_OFF_ALARM_SRC],
                     (int16_t)get_u16(g_param + P_OFF_ALARM_HIGH),
                     (int16_t)get_u16(g_param + P_OFF_ALARM_LOW));
}

/*
 * 参数变更：立即生效并标记待落盘，Flash 擦写推迟到采样点之后执行。
 * 直接在命令里擦除 4KB 页约需 60 ms，会同时冲破 NFR-1(<=50ms 应答) 与
 * NFR-2(1s 周期 ±5%)；延迟合并写既保住应答时延，也不影响周期精度。
 */
static int commit_params(const proto_frame_t *f)
{
    (void)f;
    g_param_dirty = 1;
    apply_params();
    return 0;
}

/*********************************************************************
 * @fn      send_report
 * @brief   实时数据上报（CMD=0x02），PAYLOAD 25 字节，小端
 *          前 21 字节与 v0.1 完全兼容，新增 PWM 目标/实际占空比
 */
static void send_report(const sample_t *s)
{
    uint8_t  p[25];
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
    put_u16(p + 21, pwm_out_get_target());
    put_u16(p + 23, pwm_out_get_output());

    n = proto_build(g_tx, CMD_REPORT, 0, p, 25);
    uart_send(g_tx, n);
}

/*
 * 串口助手直读文本行：上电默认只输出本行纯 ASCII 文本，老师验收时打开
 * 串口助手选 115200-8-N-1 文本模式即可直接看数，零二进制乱码，无需跑上位机。
 * 只有收到上位机合法命令帧后，才并行启用 send_report 的 0xAA55 二进制帧；
 * 文本行不含 0xAA55 帧头，上位机帧对齐状态机自动忽略，不影响二进制协议。
 */
static void send_text_line(const sample_t *s)
{
    char line[96];
    int  tv = s->temp_0p1c;
    int  ta = (tv < 0) ? -tv : tv;
    char sign = (tv < 0) ? '-' : ' ';
    int  n;

    n = snprintf(line, sizeof(line),
                 "T=%c%d.%dC Vref=%umV period=%ums seq=%u state=%u PWM=%u/%u\r\n",
                 sign, ta / 10, ta % 10,
                 (unsigned int)s->vref_mv,
                 (unsigned int)s->period_ms,
                 (unsigned int)s->seq,
                 (unsigned int)s->sys_state,
                 (unsigned int)pwm_out_get_target(),
                 (unsigned int)pwm_out_get_output());
    if(n > 0) uart_send((const uint8_t *)line, (uint16_t)n);
}

/*********************************************************************
 * @fn      send_hist_page
 * @brief   历史数据分页导出（CMD=0x21）
 */
static void send_hist_page(uint8_t seq, uint32_t start_seq, uint8_t count)
{
    uint8_t  payload[PAYLOAD_MAX];
    uint8_t  n;
    uint16_t fl;

    /* record_store_fetch 把记录按序号升序紧凑写入 payload[5..] */
    n = record_store_fetch(start_seq, count, payload + HIST_RSP_PREFIX);
    put_u32(payload, start_seq);
    payload[4] = n;

    fl = proto_build(g_tx, CMD_HIST_PAGE, seq, payload,
                      (uint8_t)(HIST_RSP_PREFIX + n * RECORD_SIZE));
    uart_send(g_tx, fl);
}

/*********************************************************************
 * @fn      handle_cmd
 * @brief   命令分发。非法帧在 uart_feed 阶段已被拦截，不会进到这里
 */
static void handle_cmd(const proto_frame_t *f)
{
    uint32_t ms;
    uint16_t u1, u2;
    int16_t  i1, i2;

    /* 收到上位机合法命令帧即开启周期二进制上报；串口助手只收文本时不发命令，
       屏幕保持纯 ASCII 可读行，不含 0xAA55 二进制乱码。非法帧不会进到这里。 */
    g_binary_report = 1;

    param_store_read(g_param);   /* 每次都从最新有效参数出发 */

    switch(f->cmd)
    {
        case CMD_VERSION:
        {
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
            { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            put_u32(g_param + P_OFF_PERIOD, ms);
            if(commit_params(f) != 0) break;
            {
                uint8_t p[4];
                put_u32(p, adc_sampler_get_period());
                { uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, p, 4); uart_send(g_tx, n); }
            }
            break;

        case CMD_SET_CAL:   /* [temp_off i16, vref_off i16] */
            if(f->len != 4) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            i1 = (int16_t)get_u16(f->payload);
            i2 = (int16_t)get_u16(f->payload + 2);
            if(i1 < -500 || i1 > 500 || i2 < -500 || i2 > 500)
            { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            put_u16(g_param + P_OFF_CAL_TEMP, (uint16_t)i1);
            put_u16(g_param + P_OFF_CAL_VREF, (uint16_t)i2);
            if(commit_params(f) != 0) break;
            send_ack(f->seq, CMD_SET_CAL, 0);
            break;

        case CMD_SET_OUTPUT:   /* [target u16, ramp_ms u16] */
            if(f->len != 4) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            u1 = get_u16(f->payload);
            u2 = get_u16(f->payload + 2);
            if(u1 > PWM_DUTY_MAX || u2 < PWM_RAMP_MIN_MS || u2 > PWM_RAMP_MAX_MS)
            { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            put_u16(g_param + P_OFF_TARGET, u1);
            put_u16(g_param + P_OFF_RAMP,   u2);
            if(commit_params(f) != 0) break;
            /* 目标变化按设定时间线性软启动，不得跳变（FS-5 / NFR-1） */
            pwm_out_set_target(u1, u2);
            {
                uint8_t p[4];
                put_u16(p,     pwm_out_get_target());
                put_u16(p + 2, pwm_out_get_ramp_ms());
                { uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, p, 4); uart_send(g_tx, n); }
            }
            break;

        case CMD_SET_ALARM:    /* [src u8, high i16, hyst u16] */
            if(f->len != 5) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            if(f->payload[0] > ALARM_SRC_VREF) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            i1 = (int16_t)get_u16(f->payload + 1);
            u2 = get_u16(f->payload + 3);
            if(u2 == 0 || u2 > 1000 || (int32_t)i1 - u2 < -30000)
            { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            g_param[P_OFF_ALARM_SRC] = f->payload[0];
            put_u16(g_param + P_OFF_ALARM_HIGH, (uint16_t)i1);
            put_u16(g_param + P_OFF_ALARM_LOW,  (uint16_t)(i1 - (int16_t)u2));
            if(commit_params(f) != 0) break;
            send_ack(f->seq, CMD_SET_ALARM, 0);
            break;

        case CMD_GET_PARAM:     /* ACK 直接带回 32 字节参数载荷 */
        {
            uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, g_param, PARAM_PAYLOAD_SIZE);
            uart_send(g_tx, n);
            break;
        }

        case CMD_GET_STATUS:    /* 状态查询，ACK 带回 22 字节状态块 */
        {
            uint8_t p[22];
            put_u32(p,      record_store_next_seq());
            put_u32(p + 4,  record_store_count());
            put_u32(p + 8,  param_store_seq());
            p[12] = param_store_active_page();
            p[13] = alarm_get_state();
            put_u16(p + 14, pwm_out_get_target());
            put_u16(p + 16, pwm_out_get_output());
            put_u16(p + 18, adc_sampler_get_period());
            p[20] = (uint8_t)uart_get_bad_frame_count();
            p[21] = (uint8_t)uart_get_overflow_count();
            { uint16_t n = proto_build(g_tx, CMD_ACK, f->seq, p, 22); uart_send(g_tx, n); }
            break;
        }

        case CMD_READ_HIST:     /* [start_seq u32, count u8] */
            if(f->len != 5) { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            {
                uint32_t st = get_u32(f->payload);
                uint8_t  ct = f->payload[4];
                if(ct == 0 || ct > HIST_MAX_RECORDS)
                { send_nak(f->seq, ERR_PARAM_RANGE); break; }
                send_hist_page(f->seq, st, ct);
            }
            break;

        case CMD_TRIGGER:       /* [action u8] */
            if(f->len != 1 || f->payload[0] > TRIG_FORCE_FAULT)
            { send_nak(f->seq, ERR_PARAM_RANGE); break; }
            {
                uint8_t st = alarm_trigger(f->payload[0]);
                send_ack(f->seq, CMD_TRIGGER, st);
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
    pwm_out_init();        /* TIM2_CH1(PA0) PWM */

    param_store_init();    /* 双备份参数区，复位自动恢复 */
    param_store_read(g_param);
    apply_params();
    alarm_init(g_param[P_OFF_ALARM_SRC],
              (int16_t)get_u16(g_param + P_OFF_ALARM_HIGH),
              (int16_t)get_u16(g_param + P_OFF_ALARM_LOW));
    pwm_out_set_target(get_u16(g_param + P_OFF_TARGET),
                       get_u16(g_param + P_OFF_RAMP));   /* 上电也做软启动 */
    record_store_init();   /* 扫描 8 页，恢复记录写位置 */

    /* 启动横幅仅用于确认串口连通；上位机按 0xAA55 帧头对齐会忽略普通文本 */
    printf("CH32V307 Monitor Terminal v%s  %s %s\r\n",
           FW_VERSION_STR, FW_BUILD_DATE, FW_BUILD_TIME);
    printf("ADC ch16/ch17 cal=%d period=%ums param(seq=%u page=%c) rec(next=%u cnt=%u)\r\n",
           (int)adc_sampler_get_cal(),
           (unsigned int)adc_sampler_get_period(),
           (unsigned int)param_store_seq(),
           param_store_active_page() ? 'B' : 'A',
           (unsigned int)record_store_next_seq(),
           (unsigned int)record_store_count());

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

        pwm_out_poll(alarm_get_state());

        if(adc_sampler_poll(&s))
        {
            s.sys_state = alarm_update(&s);
            (void)record_store_append(&s, pwm_out_get_target(), pwm_out_get_output());
            send_text_line(&s);
            if(g_binary_report) send_report(&s);

            /* 采样点刚过，距下个采样点约一个周期，此处做参数落盘不影响周期精度 */
            if(g_param_dirty)
            {
                g_param_dirty = 0;
                (void)param_store_commit(g_param);
            }
        }
    }
}
