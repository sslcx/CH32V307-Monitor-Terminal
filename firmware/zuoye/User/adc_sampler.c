/********************************** (C) COPYRIGHT *******************************
* File Name          : adc_sampler.c
* Description        : 两路片内模拟源采集、平滑滤波与周期调度（自研）
*
* 通道：ADC_Channel_TempSensor(16) 与 ADC_Channel_Vrefint(17)，均来自片内，
* 不需要任何外部器件。驱动层参考官方 EXAM/ADC/Internal_Temperature 例程，
* 校准、滑动平均窗口与周期调度为应用层自研。
*********************************************************************************/
#include "adc_sampler.h"
#include "timebase.h"
#include "debug.h"

static int16_t  g_cal_val = 0;                 /* ADC 上电自校准值（芯片自带） */
static int16_t  g_cal_temp_off = 0;            /* 用户可设：温度通道校准偏移 */
static int16_t  g_cal_vref_off = 0;            /* 用户可设：基准通道校准偏移 */
static uint16_t g_temp_win[FILTER_WINDOW];
static uint16_t g_vref_win[FILTER_WINDOW];
static uint8_t  g_win_idx = 0;
static uint8_t  g_win_cnt = 0;

static uint32_t g_period_ms = SAMPLE_PERIOD_DEFAULT_MS;
static uint32_t g_next_ms   = SAMPLE_PERIOD_DEFAULT_MS;
static uint32_t g_seq       = 0;
static uint8_t  g_bad_streak = 0;
static uint8_t  g_adc_ready  = 0;   /* 最近一次 ADC 初始化/校准是否成功 */

/* 满量程保护：12 位 ADC 顶到 4093 以上视为无效（内部基准未稳/受干扰）；
   连续 3 帧无效则重新初始化并预热 ADC，避免坏值污染滑动平均窗口且永不自恢复。
   温度换算钳位到芯片工作范围 -40~125 ℃（0.1℃ 单位），杜绝线性外推炸出几千度。*/
#define ADC_SATURATE_LIMIT   4085u
#define ADC_BAD_STREAK_MAX   3u
#define TEMP_0P1C_MIN        (-400)
#define TEMP_0P1C_MAX         1250

/* 硬件状态位等待上限（软件计数，不依赖时基）：复位/校准/EOC 一旦因上电基准未稳
   或干扰迟迟不置位，必须在有限步内退出，否则裸机主循环永久停摆、串口彻底静音。
   超时返回 0xFFFF，天然 >= ADC_SATURATE_LIMIT，直接由现有坏帧闸门与 3 帧自恢复兜住。
   20000 次约为 0.5 ms 量级，正常 EOC(~14 us)/校准远小于此，且最坏耗时不冲破周期容差。*/
#define ADC_WAIT_MAX         20000u
#define ADC_INVALID_VALUE    0xFFFFu

/*********************************************************************
 * @fn      adc_hw_init
 * @brief   ADC1 初始化与校准（驱动层，参考官方例程）
 */
static int adc_hw_init(void)
{
    ADC_InitTypeDef adc;
    uint32_t wait;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
    RCC_ADCCLKConfig(RCC_PCLK2_Div8);

    ADC_DeInit(ADC1);
    adc.ADC_Mode               = ADC_Mode_Independent;
    adc.ADC_ScanConvMode        = DISABLE;
    adc.ADC_ContinuousConvMode = DISABLE;
    adc.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_None;
    adc.ADC_DataAlign          = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &adc);

    ADC_Cmd(ADC1, ENABLE);

    ADC_BufferCmd(ADC1, DISABLE);
    ADC_ResetCalibration(ADC1);
    for(wait = ADC_WAIT_MAX; wait != 0; wait--)
    {
        if(ADC_GetResetCalibrationStatus(ADC1) == 0) break;
    }
    if(wait == 0) return -1;

    ADC_StartCalibration(ADC1);
    for(wait = ADC_WAIT_MAX; wait != 0; wait--)
    {
        if(ADC_GetCalibrationStatus(ADC1) == 0) break;
    }
    if(wait == 0) return -1;

    g_cal_val = Get_CalibrationValue(ADC1);
    ADC_BufferCmd(ADC1, ENABLE);

    ADC_TempSensorVrefintCmd(ENABLE);
    return 0;
}

/* 返回 0 成功并写出均值；校准/EOC 超时返回 -1，由上层按坏帧处理 */
static int adc_read_channel(uint8_t ch, uint16_t *out)
{
    /* 与官方 Get_ADC_Average 一致：同一通道连续多次转换、每次间隔 Delay_Ms(5)，
       取平均值（官方为 10 次，此处兼顾 NFR-1 应答时延取 3 次）；
       不手动写 STATR 清 EOC（ADC_ClearFlag 会整寄存器写 ~EOC，误置其他状态位）。*/
    uint32_t sum = 0;
    uint32_t wait;
    uint8_t  i;
    ADC_RegularChannelConfig(ADC1, ch, 1, ADC_SampleTime_239Cycles5);
    for(i = 0; i < 3; i++)
    {
        ADC_SoftwareStartConvCmd(ADC1, ENABLE);
        for(wait = ADC_WAIT_MAX; wait != 0; wait--)
        {
            if(ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) != RESET) break;
        }
        if(wait == 0) return -1;
        sum += ADC_GetConversionValue(ADC1);
        Delay_Ms(5);
    }
    *out = (uint16_t)(sum / 3);
    return 0;
}

/* 校准值补偿：芯片自校准值 + 用户可设的通道偏移，与官方 Get_ConversionVal 同逻辑 */
static uint16_t adc_apply_cal(uint16_t v, int16_t user_off)
{
    int32_t r = (int32_t)v + g_cal_val + user_off;
    if(r < 0)  return 0;
    if(r > 4095) return 4095;
    return (uint16_t)r;
}

void adc_sampler_set_cal(int16_t temp_off, int16_t vref_off)
{
    g_cal_temp_off = temp_off;
    g_cal_vref_off = vref_off;
}

static uint16_t win_average(const uint16_t *w, uint8_t n)
{
    uint32_t sum = 0;
    uint8_t  i;
    if(n == 0) return 0;
    for(i = 0; i < n; i++) sum += w[i];
    return (uint16_t)(sum / n);
}

int adc_sampler_init(void)
{
    uint8_t i;
    uint16_t dummy;

    if(adc_hw_init() != 0)
    {
        g_adc_ready = 0;
        return -1;
    }
    /* 上电后内部温度/Vrefint 基准需要稳定：先对两通道各预热 2 轮并丢弃，
       否则首次采 ch17 易读满量程(4093)，污染 8 点滑动平均窗口并持续不复。
       预热阶段任一 EOC 超时同样判初始化失败，交给 poll 的 3 帧重试机制。*/
    for(i = 0; i < 2; i++)
    {
        if(adc_read_channel(ADC_Channel_TempSensor, &dummy) != 0 ||
           adc_read_channel(ADC_Channel_Vrefint,     &dummy) != 0)
        {
            g_adc_ready = 0;
            return -1;
        }
    }
    g_adc_ready = 1;
    return 0;
}

void adc_sampler_set_period(uint32_t ms)
{
    uint32_t now = timebase_ms();

    if(ms < SAMPLE_PERIOD_MIN_MS) ms = SAMPLE_PERIOD_MIN_MS;
    if(ms > SAMPLE_PERIOD_MAX_MS) ms = SAMPLE_PERIOD_MAX_MS;

    g_period_ms = ms;
    /* 立即生效：从当前时刻起按新周期排程，不等旧周期走完 */
    g_next_ms = now + ms;
}

uint32_t adc_sampler_get_period(void)
{
    return g_period_ms;
}

int16_t adc_sampler_get_cal(void)
{
    return g_cal_val;
}

int adc_sampler_poll(sample_t *out)
{
    uint32_t now = timebase_ms();
    uint16_t t_raw, v_raw, t_avg, v_avg;
    int32_t  t_mv, tc10;

    /* 无符号差值转有符号比较，可正确处理 32 位计数器回绕 */
    if((int32_t)(now - g_next_ms) < 0) return 0;

    g_next_ms += g_period_ms;
    if((int32_t)(now - g_next_ms) >= 0)   /* 落后超过一个周期则直接对齐当前时刻 */
        g_next_ms = now + g_period_ms;

    /* 初始化未就绪或任一通道 EOC 超时 -> 0xFFFF 无效码，与满量程一样落入坏帧闸门 */
    if(!g_adc_ready)
    {
        t_raw = ADC_INVALID_VALUE;
        v_raw = ADC_INVALID_VALUE;
    }
    else
    {
        if(adc_read_channel(ADC_Channel_TempSensor, &t_raw) != 0) t_raw = ADC_INVALID_VALUE;
        else t_raw = adc_apply_cal(t_raw, g_cal_temp_off);
        if(adc_read_channel(ADC_Channel_Vrefint,     &v_raw) != 0) v_raw = ADC_INVALID_VALUE;
        else v_raw = adc_apply_cal(v_raw, g_cal_vref_off);
    }

    /* 满量程/超时无效值拒绝入窗：保持序号与 1 s 上报节奏不断链，数据暂沿用有效窗口；
       连续 3 帧异常则重初始化 ADC（重新校准 + 预热），实现长跑自恢复；
       重初始化若仍超时，保持 g_bad_streak 不清零，下个采样点立刻重试，绝不死等。*/
    if(t_raw >= ADC_SATURATE_LIMIT || v_raw >= ADC_SATURATE_LIMIT)
    {
        g_bad_streak++;
        if(g_bad_streak >= ADC_BAD_STREAK_MAX)
        {
            if(adc_sampler_init() == 0)
            {
                g_win_idx = 0;
                g_win_cnt = 0;
                g_bad_streak = 0;
            }
            else
            {
                g_bad_streak = ADC_BAD_STREAK_MAX;
            }
        }
    }
    else
    {
        g_bad_streak = 0;
        g_temp_win[g_win_idx] = t_raw;
        g_vref_win[g_win_idx] = v_raw;
        g_win_idx = (uint8_t)((g_win_idx + 1) % FILTER_WINDOW);
        if(g_win_cnt < FILTER_WINDOW) g_win_cnt++;
    }

    t_avg = win_average(g_temp_win, g_win_cnt);
    v_avg = win_average(g_vref_win, g_win_cnt);

    out->seq          = ++g_seq;
    out->timestamp_ms = now;
    out->temp_raw     = t_avg;
    out->vref_raw     = v_avg;
    out->period_ms    = (uint16_t)g_period_ms;
    out->sys_state    = SYS_NORMAL;   /* 第 1 步尚未接入告警/故障逻辑 */

    t_mv = (int32_t)t_avg * 3300 / 4096;
    tc10 = TempSensor_Volt_To_Temper(t_mv) * 10;
    if(tc10 < TEMP_0P1C_MIN) tc10 = TEMP_0P1C_MIN;
    if(tc10 > TEMP_0P1C_MAX) tc10 = TEMP_0P1C_MAX;
    out->temp_0p1c = (int16_t)tc10;
    out->vref_mv   = (uint16_t)((uint32_t)v_avg * 3300 / 4096);

    return 1;
}
