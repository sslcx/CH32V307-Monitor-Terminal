/********************************** (C) COPYRIGHT *******************************
* File Name          : uart_io.h
* Description        : USART1 中断接收 + 轮询发送 + 帧对齐（自研）
*********************************************************************************/
#ifndef __UART_IO_H
#define __UART_IO_H

#include "app_config.h"
#include "protocol.h"

void     uart_io_init(void);
void     uart_send(const uint8_t *buf, uint16_t n);

/*
 * 从接收环形缓冲里逐字节喂给帧对齐状态机。
 * 返回  1：收到完整合法帧，out 有效
 *       0：暂无完整帧
 *      -1：收到差错帧，*err 为错误码，该帧不交给命令层执行
 */
int      uart_feed(proto_frame_t *out, uint8_t *err);

uint32_t uart_get_bad_frame_count(void);
uint32_t uart_get_overflow_count(void);

#endif /* __UART_IO_H */
