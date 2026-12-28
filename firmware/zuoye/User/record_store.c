/********************************** (C) COPYRIGHT *******************************
* File Name          : record_store.c
* Description        : 带时间戳的数据记录、Flash 循环覆盖与分页读取（自研）
*
* 设计要点（FS-2 / NFR-3 / NFR-4）：
*  - 定长 32 字节记录，按 4 字节字编程，便于序号断链检查与分页导出；
*  - 每条记录自带 magic 与 CRC16，写完后立即回读校验，只有完整记录才算"已确认写入"；
*  - 8 页 4 KB 共 1024 条循环覆盖：写满后回到最旧页，仅在页首擦除一次；
*  - 上电扫描全部槽位，按最大有效序号重建写位置，断电/复位后无需元数据即可续写。
* 驱动层仅用官方 FLASH_ErasePage / FLASH_ProgramWord，环形管理为应用层自研。
*********************************************************************************/
#include "record_store.h"
#include "protocol.h"

static uint32_t g_next_seq;
static uint16_t g_next_index;      /* 0..RECORD_CAPACITY-1 */
static uint32_t g_count;            /* 已写入有效记录总数（含被覆盖的） */
static uint32_t g_write_count;

static uint32_t slot_addr(uint16_t idx)
{
    return RECORD_BASE + (uint32_t)idx * RECORD_SIZE;
}

static uint32_t page_of(uint16_t idx)
{
    return RECORD_BASE + (uint32_t)(idx / RECORD_PER_PAGE) * FLASH_PAGE_SIZE;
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

static void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8);
}

/* 槽位是否为已擦除状态。
   CH32V30x 擦除后读出并非 0xFF：官方 EXAM/FLASH/FLASH_Program 例程注释明确写
   "The erased part reads non-0xFF: Word reading - 0xe339e339"。
   实测 FLASH_ErasePage 后整页按字读为 0xE339E339，故两种值都视为空白。 */
static int slot_blank(uint16_t idx)
{
    const uint32_t *p = (const uint32_t *)slot_addr(idx);
    uint8_t i;
    for(i = 0; i < RECORD_SIZE / 4; i++)
    {
        if(p[i] != 0xFFFFFFFFu && p[i] != 0xE339E339u) return 0;
    }
    return 1;
}

/* 校验记录有效：magic 正确且 CRC 覆盖 [0..27] 相符 */
static int rec_valid(uint16_t idx, uint32_t *seq)
{
    const uint8_t *p = (const uint8_t *)slot_addr(idx);
    uint16_t crc_recv, crc_calc;

    if(rd_u32(p + R_OFF_MAGIC) != RECORD_MAGIC) return 0;
    crc_recv = (uint16_t)(((uint16_t)p[R_OFF_CRC] << 8) | p[R_OFF_CRC + 1]);
    crc_calc = proto_crc16(p, R_OFF_CRC);
    if(crc_recv != crc_calc) return 0;
    if(seq) *seq = rd_u32(p + R_OFF_SEQ);
    return 1;
}

static int erase_page(uint32_t addr)
{
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_BSY | FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    if(FLASH_ErasePage(addr) != FLASH_COMPLETE) { FLASH_Lock(); return -1; }
    FLASH_Lock();
    return 0;
}

/* 把 32 字节记录按字写入并回读校验 */
static int program_rec(uint16_t idx, const uint8_t *rec)
{
    uint32_t addr = slot_addr(idx);
    uint32_t w;
    uint8_t  i;
    uint16_t crc_recv, crc_calc;

    FLASH_Unlock();
    for(i = 0; i < RECORD_SIZE; i += 4)
    {
        w = (uint32_t)rec[i] | ((uint32_t)rec[i+1] << 8) |
            ((uint32_t)rec[i+2] << 16) | ((uint32_t)rec[i+3] << 24);
        if(FLASH_ProgramWord(addr + i, w) != FLASH_COMPLETE) { FLASH_Lock(); return -1; }
    }
    FLASH_Lock();

    {
        const uint8_t *p = (const uint8_t *)addr;
        if(rd_u32(p + R_OFF_MAGIC) != RECORD_MAGIC) return -1;
        crc_recv = (uint16_t)(((uint16_t)p[R_OFF_CRC] << 8) | p[R_OFF_CRC + 1]);
        crc_calc = proto_crc16(p, R_OFF_CRC);
        if(crc_recv != crc_calc) return -1;
    }
    return 0;
}

void record_store_init(void)
{
    uint16_t i;
    uint32_t best_seq = 0, seq;
    int      best_idx = -1;

    for(i = 0; i < RECORD_CAPACITY; i++)
    {
        if(rec_valid(i, &seq))
        {
            if(seq >= best_seq) { best_seq = seq; best_idx = (int)i; }
            g_count++;
        }
    }

    if(best_idx < 0)
    {
        g_next_seq   = 1;
        g_next_index = 0;
    }
    else
    {
        g_next_seq   = best_seq + 1;
        g_next_index = (uint16_t)((best_idx + 1) % RECORD_CAPACITY);
    }
    g_write_count = 0;
}

int record_store_append(const sample_t *s, uint16_t target, uint16_t actual)
{
    uint8_t  rec[RECORD_SIZE];
    uint8_t  i, attempt;
    uint16_t idx = g_next_index;
    uint16_t crc;

    for(i = 0; i < RECORD_SIZE; i++) rec[i] = 0xFF;
    wr_u32(rec + R_OFF_SEQ,      g_next_seq);
    wr_u32(rec + R_OFF_TS,       s->timestamp_ms);
    wr_u16(rec + R_OFF_TEMP_RAW, s->temp_raw);
    wr_u16(rec + R_OFF_VREF_RAW, s->vref_raw);
    wr_u16(rec + R_OFF_TEMP_0P1C,(uint16_t)s->temp_0p1c);
    wr_u16(rec + R_OFF_VREF_MV,  s->vref_mv);
    wr_u16(rec + R_OFF_PERIOD,   s->period_ms);
    wr_u16(rec + R_OFF_TARGET,   target);
    wr_u16(rec + R_OFF_ACTUAL,   actual);
    rec[R_OFF_STATE] = s->sys_state;
    wr_u32(rec + R_OFF_MAGIC,   RECORD_MAGIC);
    crc = proto_crc16(rec, R_OFF_CRC);
    rec[R_OFF_CRC]     = (uint8_t)(crc >> 8);
    rec[R_OFF_CRC + 1] = (uint8_t)(crc & 0xFF);

    /* 循环覆盖：页首且非空白时擦整页（该页为最旧数据） */
    if((idx % RECORD_PER_PAGE) == 0 && !slot_blank(idx))
    {
        if(erase_page(page_of(idx)) != 0) return -1;
    }

    /* 掉电可能留下 CRC 无效的残片，顺延找空槽，不擦页以保全同页已确认记录 */
    for(attempt = 0; attempt < 8; attempt++)
    {
        if(slot_blank(idx)) break;
        idx = (uint16_t)((idx + 1) % RECORD_CAPACITY);
    }
    if(attempt >= 8) return -1;

    if(program_rec(idx, rec) != 0) return -1;

    g_next_seq++;
    g_next_index = (uint16_t)((idx + 1) % RECORD_CAPACITY);
    g_count++;
    g_write_count++;
    return 0;
}

uint8_t record_store_fetch(uint32_t start_seq, uint8_t count, uint8_t *out)
{
    uint8_t  got[HIST_MAX_RECORDS];
    uint8_t  tmp[HIST_MAX_RECORDS][RECORD_SIZE];
    uint8_t  i, n = 0, k;
    uint16_t idx;
    uint32_t seq;

    if(count > HIST_MAX_RECORDS) count = HIST_MAX_RECORDS;
    for(i = 0; i < count; i++) got[i] = 0;

    /* 单次全表扫描：把落在 [start, start+count) 的有效记录按序号归位 */
    for(idx = 0; idx < RECORD_CAPACITY; idx++)
    {
        if(!rec_valid(idx, &seq)) continue;
        if(seq < start_seq || seq >= start_seq + count) continue;
        k = (uint8_t)(seq - start_seq);
        if(got[k]) continue;
        {
            const uint8_t *p = (const uint8_t *)slot_addr(idx);
            for(i = 0; i < RECORD_SIZE; i++) tmp[k][i] = p[i];
        }
        got[k] = 1;
    }

    for(k = 0; k < count; k++)
    {
        if(!got[k]) continue;
        for(i = 0; i < RECORD_SIZE; i++) out[n * RECORD_SIZE + i] = tmp[k][i];
        n++;
    }
    return n;
}

uint32_t record_store_next_seq(void)     { return g_next_seq; }
uint32_t record_store_count(void)         { return g_count; }
uint32_t record_store_write_count(void)   { return g_write_count; }
