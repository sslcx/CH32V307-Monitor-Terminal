/********************************** (C) COPYRIGHT *******************************
* File Name          : param_store.c
* Description        : 运行参数掉电保存与复位恢复（自研）
*
* 页内镜像布局（44 字节，其余为 0xFF）：
*   [0..3]   magic = 0x5041524D ("PARM")
*   [4..7]   seq   = 单调递增的提交序号
*   [8..9]   len   = PARAM_PAYLOAD_SIZE
*   [10..11] crc16 = CRC16-CCITT，覆盖 [0..9] 与 [12..43]
*   [12..43] payload
*
* 写入用官方库的 FLASH_ErasePage / FLASH_ProgramWord（驱动层），
* 双页交替、提交顺序、CRC 与异常恢复为应用层自研设计。
*********************************************************************************/
#include "param_store.h"
#include "protocol.h"

#define PARAM_IMG_SIZE   44u
#define IMG_OFF_MAGIC   0u
#define IMG_OFF_SEQ     4u
#define IMG_OFF_LEN     8u
#define IMG_OFF_CRC     10u
#define IMG_OFF_DATA    12u

static uint8_t  g_payload[PARAM_PAYLOAD_SIZE];
static uint32_t g_seq;
static uint8_t  g_active;          /* 0=A, 1=B */
static uint32_t g_write_count;

static uint32_t page_addr(uint8_t idx)
{
    return idx ? PARAM_PAGE_B : PARAM_PAGE_A;
}

static uint16_t img_crc(const uint8_t *b)
{
    /* CRC 覆盖 magic/seq/len（CRC 字段置 0）与 payload，合并成一段计算 */
    uint8_t  tmp[IMG_OFF_DATA + PARAM_PAYLOAD_SIZE];
    uint16_t i;
    for(i = 0; i < IMG_OFF_DATA + PARAM_PAYLOAD_SIZE; i++) tmp[i] = b[i];
    return proto_crc16(tmp, (uint16_t)(IMG_OFF_DATA + PARAM_PAYLOAD_SIZE));
}

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);  p[3] = (uint8_t)(v >> 24);
}

/* 校验某一页镜像是否完整有效；有效时把 payload 拷到 out */
static int img_valid(uint32_t addr, uint8_t *out, uint32_t *seq)
{
    const uint8_t *p = (const uint8_t *)addr;
    uint8_t  tmp[IMG_OFF_DATA + PARAM_PAYLOAD_SIZE];
    uint16_t i, crc_recv, crc_calc;
    uint32_t magic, len;

    magic = rd_u32(p + IMG_OFF_MAGIC);
    if(magic != PARAM_MAGIC) return 0;
    len = (uint32_t)(p[IMG_OFF_LEN] | ((uint16_t)p[IMG_OFF_LEN + 1] << 8));
    if(len != PARAM_PAYLOAD_SIZE) return 0;

    for(i = 0; i < IMG_OFF_DATA + PARAM_PAYLOAD_SIZE; i++) tmp[i] = p[i];
    /* 与 proto_build 一致：先发高字节，后发低字节 */
    crc_recv = (uint16_t)(((uint16_t)tmp[IMG_OFF_CRC] << 8) | tmp[IMG_OFF_CRC + 1]);
    tmp[IMG_OFF_CRC] = 0; tmp[IMG_OFF_CRC + 1] = 0;   /* CRC 字段本身不参与 */
    crc_calc = img_crc(tmp);
    if(crc_recv != crc_calc) return 0;

    *seq = rd_u32(tmp + IMG_OFF_SEQ);
    if(out) for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) out[i] = tmp[IMG_OFF_DATA + i];
    return 1;
}

/* 把默认值填进 g_payload */
static void load_defaults(void)
{
    uint8_t i;
    for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) g_payload[i] = 0;
    wr_u32(g_payload + P_OFF_PERIOD, SAMPLE_PERIOD_DEFAULT_MS);
    g_payload[P_OFF_CAL_TEMP]     = 0; g_payload[P_OFF_CAL_TEMP + 1] = 0;
    g_payload[P_OFF_CAL_VREF]     = 0; g_payload[P_OFF_CAL_VREF + 1] = 0;
    g_payload[P_OFF_TARGET]       = (uint8_t)(PWM_DUTY_DEFAULT & 0xFF);
    g_payload[P_OFF_TARGET + 1]   = (uint8_t)(PWM_DUTY_DEFAULT >> 8);
    g_payload[P_OFF_RAMP]         = (uint8_t)(PWM_RAMP_DEFAULT_MS & 0xFF);
    g_payload[P_OFF_RAMP + 1]     = (uint8_t)(PWM_RAMP_DEFAULT_MS >> 8);
    g_payload[P_OFF_ALARM_SRC]    = ALARM_DEFAULT_SRC;
    g_payload[P_OFF_ALARM_HIGH]   = (uint8_t)((uint16_t)ALARM_DEFAULT_HIGH & 0xFF);
    g_payload[P_OFF_ALARM_HIGH+1] = (uint8_t)((uint16_t)ALARM_DEFAULT_HIGH >> 8);
    g_payload[P_OFF_ALARM_LOW]    = (uint8_t)((uint16_t)(ALARM_DEFAULT_HIGH-ALARM_DEFAULT_HYST) & 0xFF);
    g_payload[P_OFF_ALARM_LOW+1] = (uint8_t)((uint16_t)(ALARM_DEFAULT_HIGH-ALARM_DEFAULT_HYST) >> 8);
}

/* 按 4 字节对齐写镜像；len 为 4 的倍数（PARAM_IMG_SIZE=44 满足） */
static int img_write(uint32_t addr, const uint8_t *img)
{
    uint32_t i;
    uint32_t w;

    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_BSY | FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    if(FLASH_ErasePage(addr) != FLASH_COMPLETE) { FLASH_Lock(); return -1; }

    for(i = 0; i < PARAM_IMG_SIZE; i += 4)
    {
        w = (uint32_t)img[i] | ((uint32_t)img[i+1] << 8) |
            ((uint32_t)img[i+2] << 16) | ((uint32_t)img[i+3] << 24);
        if(FLASH_ProgramWord(addr + i, w) != FLASH_COMPLETE) { FLASH_Lock(); return -1; }
    }
    FLASH_Lock();
    return 0;
}

void param_store_init(void)
{
    uint8_t  a[PARAM_PAYLOAD_SIZE], b[PARAM_PAYLOAD_SIZE];
    uint32_t sa = 0, sb = 0;
    int      va, vb;

    va = img_valid(PARAM_PAGE_A, a, &sa);
    vb = img_valid(PARAM_PAGE_B, b, &sb);

    if(va && vb)
    {
        if(sa >= sb) { g_active = 0; g_seq = sa; }
        else         { g_active = 1; g_seq = sb; }
    }
    else if(va) { g_active = 0; g_seq = sa; }
    else if(vb) { g_active = 1; g_seq = sb; }
    else
    {
        /* 首次上电或两页都损坏：写默认参数，从 A 页开始 */
        g_active = 0; g_seq = 0;
        load_defaults();
        param_store_commit(g_payload);
        return;
    }

    {
        uint8_t  tmp[PARAM_PAYLOAD_SIZE];
        (void)img_valid(page_addr(g_active), tmp, &g_seq);
        { uint8_t i; for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) g_payload[i] = tmp[i]; }
    }
}

void param_store_read(uint8_t dst[PARAM_PAYLOAD_SIZE])
{
    uint8_t i;
    for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) dst[i] = g_payload[i];
}

int param_store_commit(const uint8_t src[PARAM_PAYLOAD_SIZE])
{
    uint8_t  img[PARAM_IMG_SIZE];
    uint8_t  i;
    uint8_t  dst_page = (uint8_t)(g_active ? 0 : 1);
    uint32_t addr = page_addr(dst_page);
    uint32_t new_seq = g_seq + 1;
    uint16_t crc;
    uint8_t  back[PARAM_PAYLOAD_SIZE];
    uint32_t chk;

    for(i = 0; i < PARAM_IMG_SIZE; i++) img[i] = 0xFF;
    wr_u32(img + IMG_OFF_MAGIC, PARAM_MAGIC);
    wr_u32(img + IMG_OFF_SEQ,   new_seq);
    img[IMG_OFF_LEN]     = (uint8_t)(PARAM_PAYLOAD_SIZE & 0xFF);
    img[IMG_OFF_LEN + 1] = (uint8_t)(PARAM_PAYLOAD_SIZE >> 8);
    img[IMG_OFF_CRC]     = 0; img[IMG_OFF_CRC + 1] = 0;
    for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) img[IMG_OFF_DATA + i] = src[i];
    crc = img_crc(img);
    img[IMG_OFF_CRC]     = (uint8_t)(crc >> 8);
    img[IMG_OFF_CRC + 1] = (uint8_t)(crc & 0xFF);

    if(img_write(addr, img) != 0) return -1;
    if(!img_valid(addr, back, &chk)) return -1;
    if(chk != new_seq) return -1;
    for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) if(back[i] != src[i]) return -1;

    /* 新页完整写入并校验通过后才切换有效页 */
    g_active = dst_page;
    g_seq = new_seq;
    g_write_count++;
    for(i = 0; i < PARAM_PAYLOAD_SIZE; i++) g_payload[i] = src[i];
    return 0;
}

uint32_t param_store_seq(void)          { return g_seq; }
uint8_t  param_store_active_page(void)  { return g_active; }
uint32_t param_store_write_count(void)  { return g_write_count; }
