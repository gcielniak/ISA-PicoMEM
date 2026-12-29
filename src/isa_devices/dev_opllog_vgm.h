#pragma once
/* VGM output of the OPL register logger. Runs on core 0 only. See dev_opllog.h */
#include <stdint.h>
#include <stdbool.h>
#include "dev_opllog.h"

#define VGM_HEADER_SIZE 0x80
#define VGM_REGS        0x200      // Registers of an OPL3 (2 banks)
#define VGM_CMD_END     0x66

// Add bytes to the file, return false if the SD write failed (dev_opllog_file.cpp)
extern bool opllog_put(const void *data, uint32_t size);

// regs: buffer of VGM_REGS bytes, used until the end of the log
extern void vgm_start(uint8_t *regs);
extern bool vgm_event(const opl_event_t *ev);
// Write the end of the file, with a note if some writes were lost. pos: current file size
extern bool vgm_end(uint32_t pos, uint32_t lost);
extern void vgm_header(uint8_t *header, uint32_t file_size);
