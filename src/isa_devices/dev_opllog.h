#pragma once
/* OPL register capture: records the OPL writes seen on the ISA bus in a RAM buffer.
   The PicoMEM only listens, a real OPL card must answer the port reads. */
#include <stdint.h>
#include <stdbool.h>

typedef struct {
  uint64_t time_us;     // Since the capture start
  uint32_t lost;        // If not 0: number of writes lost at this point, no register data
  uint16_t reg;         // 0-1FFh, Bit 8 is the OPL3 bank
  uint8_t  value;
  uint8_t  source;      // 0: 388h-38Bh, 1: SB port+0 to 3, 2: SB port+8 to B
} opl_event_t;

extern volatile bool dev_opllog_active;

// sb_port: Sound Blaster base port to listen to in addition to 388h, 0 if none
extern bool dev_opllog_capture_start(uint16_t sb_port);        // Core 0
extern void dev_opllog_capture_stop(void);                     // Core 0
extern bool dev_opllog_read(opl_event_t *ev);                  // Core 0, false if no event
extern void dev_opllog_iow(uint32_t Addr, uint8_t Data);       // Core 1
