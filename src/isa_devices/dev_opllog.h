#pragma once
/* OPL register logger: records the OPL writes seen on the ISA bus to the SD card.
   The PicoMEM only listens, a real OPL card must answer the port reads.
   It can play the logged writes at the same time, with the emulated OPL.
   dev_opllog.cpp      : Capture to a RAM buffer
   dev_opllog_file.cpp : Log file and commands. OPLLOG.md has the link to the file format
   dev_opllog_vgm.cpp  : Content of the VGM files */
#include <stdint.h>
#include <stdbool.h>

// *** Commands (CMD_OplLog arguments)
// 210h to 280h : Start, listen to 388h and to this Sound Blaster base port
#define OPLLOG_ARG_STOP    0
#define OPLLOG_ARG_START   1      // Start, listen to 388h only
#define OPLLOG_ARG_STATUS  2      // Return the status
#define OPLLOG_ARG_LOST    3      // Return the number of lost writes (65535 max)
#define OPLLOG_ARG_FILENB  4      // Return the number of the last log file
#define OPLLOG_ARG_BUFFER  5      // Return the buffer size, in number of writes
#define OPLLOG_ARG_FORMAT  6      // Return the type of the last file: 0: .LOG, 1: .VGM
#define OPLLOG_ARG_MUTE    7      // No sound, also for the current log. Return 0
#define OPLLOG_ARG_SOUND   8      // Play what is logged, from the next log. Return 1 or OPLLOG_ERR_AUDIO
#define OPLLOG_ARG_PLAYING 9      // Return 1 if the current log is played
#define OPLLOG_ARG_VGM     0x8000 // Add to a start command: write a VGM file and not a log

// Status, returned by the commands
#define OPLLOG_STOPPED     0
#define OPLLOG_RUNNING     1
#define OPLLOG_ERR_SD      2      // No SD, or the file can't be created
#define OPLLOG_ERR_PSRAM   3      // EMS or PSRAM RAM in use (Same SPI pins as the SD on PicoMEM 1)
#define OPLLOG_ERR_PORT    4      // Port used by another PicoMEM device
#define OPLLOG_ERR_WRITE   5      // SD write error, the log was stopped
#define OPLLOG_ERR_ARG     6
#define OPLLOG_ERR_RAM     7      // Not enough free RAM for the buffer
#define OPLLOG_ERR_AUDIO   8      // The PicoMEM audio output is disabled

extern uint16_t dev_opllog_cmd(uint16_t arg);      // Core 0
extern void     dev_opllog_update(void);           // Core 0 main loop
extern void     dev_opllog_stop(void);             // Core 0, does nothing if not started

// *** Capture
typedef struct {
  uint64_t time_us;     // Since the capture start
  uint32_t lost;        // If not 0: number of writes lost at this point, no register data
  uint16_t reg;         // 0-1FFh, Bit 8 is the OPL3 bank
  uint8_t  value;
  uint8_t  source;      // 0: 388h-38Bh, 1: SB port+0 to 3, 2: SB port+8 to B
} opl_event_t;

extern volatile bool dev_opllog_active;

// sb_port: Sound Blaster base port to listen to in addition to 388h, 0 if none
// size: Number of 32 bit words of the buffer, power of 2
// sound: play the writes, the audio output must be enabled
// Return false if a port is used by another device
extern bool     dev_opllog_capture_start(uint16_t sb_port, uint32_t *buffer, uint32_t size, bool sound);  // Core 0
extern void     dev_opllog_capture_stop(void);                 // Core 0, the events can still be read after
extern bool     dev_opllog_read(opl_event_t *ev);              // Core 0, false if no event
extern void     dev_opllog_play(void);                         // Core 0, before the sound rendering
extern void     dev_opllog_sound_init(void);                   // Core 0, before the first start with sound
extern bool     dev_opllog_playing(void);
extern void     dev_opllog_mute(void);                         // Core 0, stop the sound and not the log
extern uint32_t dev_opllog_pending(void);                      // Core 0, used size of the buffer
extern uint32_t dev_opllog_lost_pending(void);                 // Lost writes not yet returned by dev_opllog_read
extern uint64_t dev_opllog_time(void);                         // Time since the capture start
extern void     dev_opllog_iow(uint32_t Addr, uint8_t Data);   // Core 1
