#ifndef BSP_ESP8266_H
#define BSP_ESP8266_H
#include <stdint.h>
#include <stddef.h>

/* 上电初始化：复位模块、关回显、设 Station 模式、测 AT 连通。0=成功 */
int  bsp_esp8266_init(void);

/* 发一条 AT 指令并等响应。
 * cmd:       指令串(不含 \r\n，函数自动补)
 * expect:    期望关键字(如 "OK"、">"、"+CWJAP:1")；NULL=默认等 "OK"
 * resp_buf:  收到的完整响应(含 \r\n)；NULL=不要
 * resp_size: resp_buf 容量
 * timeout_ms:最长等待
 * 返回 0=命中 expect，-1=超时或出现 ERROR/FAIL */
int  bsp_esp8266_send_at(const char * cmd, const char * expect,
                         char * resp_buf, size_t resp_size, uint32_t timeout_ms);

/* AT+CIPSEND 拿到 '>' 后，发原始字节(如 HTTP 请求体) */
int  bsp_esp8266_send_raw(const uint8_t * data, size_t len);

/* 等一个 "+IPD,len:data" 包，把 data 部分写入 out。返回字节数，<0=超时。
 * 7.5 天气流程用它收 HTTP 响应体。 */
int  bsp_esp8266_wait_ipd(uint8_t * out, size_t out_size, uint32_t timeout_ms);
#endif
