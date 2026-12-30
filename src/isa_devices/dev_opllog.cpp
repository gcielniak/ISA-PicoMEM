/* OPL register capture. See dev_opllog.h

   Core 1 (ISA bus) pushes 32 bit words in a ring buffer, core 0 reads them back as events.
   Core 1 never waits: if the ring is full, the write is counted as lost.

   Sound (optional): core 0 also sends the captured writes to the emulated OPL, just before it
   renders the sound. The capture on core 1 is the same with and without sound. */

#include <string.h>
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "../pm_gvars.h"
#include "pm_defines.h"
#include "dev_picomem_io.h"
#include "dev_adlib.h"
#include "dev_opllog.h"
#include "opl.h"

// Ring words. Type in bits 31-30
// WRITE : 29-19 delta time (us), 18-17 source, 16-8 register, 7-0 value
// WAIT  : 29-0  time to add, in 2048us units
// LOST  : 29-0  number of writes lost
#define RW_WRITE  0u
#define RW_WAIT   (1u<<30)
#define RW_LOST   (2u<<30)
#define DELTA_BITS 11

volatile bool dev_opllog_active=false;

static uint32_t *ring;
static uint32_t ring_size;              // Power of 2
static volatile uint32_t ring_head;     // Written by core 1 only
static volatile uint32_t ring_tail;     // Written by core 0 only

// Core 1 variables (Initialized by core 0 when not active)
static uint64_t last_time;
static volatile uint32_t lost_pending;
static uint8_t  opl_index[3];           // Selected register, one per port block
static uint8_t  opl_bank[3];

// Core 0 variables
static uint64_t start_time;
static uint64_t cur_time;
static uint16_t sb_port;
static bool     adlib_was_on;
static bool     play;                   // Play the captured writes
static bool     play_opl3;              // The program uses the OPL3 mode
static uint32_t play_pos;               // Next ring word to play, never behind ring_tail

//**************** Core 1 : Capture ****************

static void __time_critical_func(opllog_push)(uint32_t src, uint32_t reg, uint32_t value)
{
  uint64_t now   = time_us_64();
  uint32_t head  = ring_head;
  uint32_t space = ring_size-(head-ring_tail);

  if (space<3) { lost_pending=lost_pending+1; return; }   // Worst case is LOST + WAIT + WRITE

  if (lost_pending) {
    ring[head++ & (ring_size-1)] = RW_LOST | lost_pending;
    lost_pending=0;
  }
  uint64_t delta = now-last_time;
  uint32_t wait  = (uint32_t) (delta>>DELTA_BITS);
  if (wait) ring[head++ & (ring_size-1)] = RW_WAIT | (wait & 0x3FFFFFFFu);

  ring[head++ & (ring_size-1)] = RW_WRITE | (((uint32_t) delta & ((1u<<DELTA_BITS)-1))<<19)
                           | (src<<17) | (reg<<8) | value;
  last_time=now;
  __dmb();            // The data must be visible before the new head
  ring_head=head;
}

void __time_critical_func(dev_opllog_iow)(uint32_t Addr, uint8_t Data)
{
  uint32_t src;
  if (Addr>=0x380) {
    if (Addr&0x04) return;                   // 38Ch-38Fh
    src=0;
  } else {
    if (Addr&0x04) return;                   // Sound Blaster mixer / DSP ports
    src=(Addr&0x08) ? 2 : 1;
  }
  if (Addr&0x01) {
    opllog_push(src, ((uint32_t) opl_bank[src]<<8) | opl_index[src], Data);
  } else {
    opl_index[src]=Data;
    opl_bank[src]=(Addr>>1)&0x01;
  }
}

//**************** Core 0 : Control and read ****************

static bool port_available(uint32_t port)
{
  uint8_t t=GetPortType(port);
  return t==DEV_NULL || t==DEV_ADLIB;
}

void dev_opllog_sound_init()
{
  static bool done;
  if (!done && !dev_adlib_installed()) OPL_Pico_Init(0x388);     // Already done if installed
  done=true;
}

static void play_word(uint32_t w)
{
  if (w & (RW_WAIT|RW_LOST)) return;
  uint32_t reg=(w>>8) & 0x1FF;
  if (reg==0x105) play_opl3=w & 1;
  // With an OPL2, the Sound Blaster ports +0 to +3 are the CMS chips and there is no bank 1
  else if (!play_opl3 && (((w>>17) & 3)==1 || (reg & 0x100))) return;
  OPL_Pico_WriteRegister(reg,w & 0xFF);
  dev_adlib.delay=0;            // The main loop stops the mixing 4s after the last write
  dev_adlib_enable_mix();
}

void dev_opllog_play()
{
  if (!play) return;
  uint32_t head=ring_head;
  __dmb();
  while (play_pos!=head) play_word(ring[play_pos++ & (ring_size-1)]);
}

bool dev_opllog_capture_start(uint16_t port, uint32_t *buffer, uint32_t size, bool sound)
{
  if (dev_opllog_active) return false;
  if (!port_available(0x388)) return false;
  if (port && (!port_available(port) || !port_available(port+8))) return false;
  sb_port=port;

  adlib_was_on=dev_adlib_installed();       // The emulated Adlib would answer in place of the real one
  if (adlib_was_on) dev_adlib_remove();

  ring=buffer;
  ring_size=size;
  ring_head=ring_tail=0;
  lost_pending=0;
  memset(opl_index,0,sizeof(opl_index));
  memset(opl_bank,0,sizeof(opl_bank));
  cur_time=0;
  play=sound;
  play_opl3=false;
  play_pos=0;
  if (play) {
    // OPL_Pico_Init takes 0.7s, so it is done only once, in dev_opllog_sound_init
    OPL_Pico_WriteRegister(0x105,1);
    for (uint32_t reg=0;reg<0x200;reg++) {      // FFh first, to also stop the notes of the last log
      if (reg==0x105 || (reg>=0x02 && reg<=0x04)) continue;
      OPL_Pico_WriteRegister(reg,0xFF);
      OPL_Pico_WriteRegister(reg,0);
    }
    OPL_Pico_WriteRegister(0x105,0);
    dev_adlib.delay=0;
    dev_adlib_enable_mix();
  }
  start_time=last_time=time_us_64();
  __dmb();
  dev_opllog_active=true;
  __dmb();
  SetPortType(0x388,DEV_ADLIB,1);
  if (sb_port) SetPortType(sb_port,DEV_ADLIB,2);
  return true;
}

void dev_opllog_mute()
{
  if (!play) return;
  play=false;
  dev_adlib_disable_mix();
}

void dev_opllog_capture_stop()
{
  if (!dev_opllog_active) return;
  DelPortType(DEV_ADLIB);
  busy_wait_us(20);            // Let core 1 complete the current I/O
  dev_opllog_active=false;
  __dmb();
  dev_opllog_mute();
  if (adlib_was_on) dev_adlib_install();
}

uint32_t dev_opllog_pending()      { return ring_head-ring_tail; }
bool     dev_opllog_playing()      { return play; }
uint32_t dev_opllog_lost_pending() { return lost_pending; }
uint64_t dev_opllog_time()         { return time_us_64()-start_time; }

bool dev_opllog_read(opl_event_t *ev)
{
  uint32_t tail=ring_tail;
  while (tail!=ring_head) {
    __dmb();
    uint32_t w=ring[tail & (ring_size-1)];
    if (play && play_pos==tail) {      // Captured after the last dev_opllog_play
      play_word(w);
      play_pos++;
    }
    tail++;
    __dmb();
    ring_tail=tail;
    if (w & RW_WAIT) {
      cur_time+=(uint64_t) (w & 0x3FFFFFFFu)<<DELTA_BITS;
      continue;
    }
    ev->lost=0;
    if (w & RW_LOST) {
      ev->lost=w & 0x3FFFFFFFu;
    } else {
      cur_time+=(w>>19) & ((1u<<DELTA_BITS)-1);
      ev->source=(w>>17) & 3;
      ev->reg=(w>>8) & 0x1FF;
      ev->value=(uint8_t) w;
    }
    ev->time_us=cur_time;
    return true;
  }
  return false;
}
