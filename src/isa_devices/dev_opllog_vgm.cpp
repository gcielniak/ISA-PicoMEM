/* VGM output of the OPL register logger. See dev_opllog.h and OPLLOG.md
   Gives the same music data as opllog2vgm.py (github.com/gcielniak/opllogger):
   - The writes before the first note are at time 0, to not have a silence at the start
   - The timer registers are removed */

#include <string.h>
#include "dev_opllog_vgm.h"

#define VGM_RATE    44100u
#define TAIL        VGM_RATE        // 1 second after the last write
#define OPL2_CLOCK  3579545u
#define OPL3_CLOCK  14318180u
#define CMD_OPL2    0x5A
#define CMD_OPL3    0x5E            // 5Fh for the bank 1
#define CMD_WAIT    0x61

static uint8_t *vgm_regs;           // Last value of the registers, to be able to switch to OPL3
static bool     vgm_opl3;
static bool     vgm_playing;        // The first note was seen
static uint64_t vgm_start_us;       // Time of the first note
static uint32_t vgm_samples;        // Current position
static uint32_t vgm_gd3;            // Position of the GD3 tag in the file, 0 if none

void vgm_start(uint8_t *regs)
{
  vgm_regs=regs;
  memset(vgm_regs,0,VGM_REGS);
  vgm_opl3=false;
  vgm_playing=false;
  vgm_samples=0;
  vgm_gd3=0;
}

static bool put_wait(uint32_t samples)
{
  while (samples) {
    uint32_t nb=samples<0xFFFF ? samples : 0xFFFF;
    uint8_t cmd[3]={CMD_WAIT,(uint8_t) nb,(uint8_t) (nb>>8)};
    if (!opllog_put(cmd,3)) return false;
    vgm_samples+=nb;
    samples-=nb;
  }
  return true;
}

static bool put_reg(uint32_t reg, uint8_t value)
{
  uint8_t cmd[3]={(uint8_t) (vgm_opl3 ? CMD_OPL3+(reg>>8) : CMD_OPL2),(uint8_t) reg,value};
  return opllog_put(cmd,3);
}

static bool is_key_on(uint32_t reg, uint8_t value)
{
  reg&=0xFF;
  if (reg>=0xB0 && reg<=0xB8) return value & 0x20;
  return reg==0xBD && (value & 0x20) && (value & 0x1F);
}

static bool is_key_reg(uint32_t reg)
{
  reg&=0xFF;
  return (reg>=0xB0 && reg<=0xB8) || reg==0xBD;
}

// A VGM file describes one chip. The program uses an OPL3: send again to this chip what
// was written until now. The file header will not have the OPL2, so its commands are ignored.
static bool switch_to_opl3()
{
  vgm_opl3=true;
  if (!put_reg(0x105,vgm_regs[0x105])) return false;
  for (int keys=0;keys<2;keys++)        // The key on registers are the last ones
    for (uint32_t reg=0;reg<VGM_REGS;reg++)
      if (vgm_regs[reg] && reg!=0x105 && is_key_reg(reg)==(keys==1) && !put_reg(reg,vgm_regs[reg])) return false;
  return true;
}

bool vgm_event(const opl_event_t *ev)
{
  if (ev->lost) return true;                                   // Reported at the end
  if (ev->reg>=0x02 && ev->reg<=0x04) return true;             // Timers

  vgm_regs[ev->reg]=ev->value;
  bool to_opl3=!vgm_opl3 && ev->reg==0x105 && (ev->value & 1);
  // With an OPL2, the Sound Blaster ports +0 to +3 are the CMS chips and there is no bank 1
  if (!vgm_opl3 && !to_opl3 && (ev->source==1 || (ev->reg & 0x100))) return true;

  if (!vgm_playing && is_key_on(ev->reg,ev->value)) {
    vgm_playing=true;
    vgm_start_us=ev->time_us;
  }
  if (vgm_playing) {
    // Convert the time since the start, so that the rounding errors do not add up
    uint64_t sample=((ev->time_us-vgm_start_us)*VGM_RATE+500000u)/1000000u;
    if (!put_wait((uint32_t) sample-vgm_samples)) return false;
  }
  return to_opl3 ? switch_to_opl3() : put_reg(ev->reg,ev->value);
}

static bool put_text(const char *text)
{
  do {
    uint8_t c[2]={(uint8_t) *text,0};      // UTF-16
    if (!opllog_put(c,2)) return false;
  } while (*text++);
  return true;
}

bool vgm_end(uint32_t pos, uint32_t lost)
{
  // Track, game (English then Japanese), system x2, author x2, date, VGM creator, notes
  char note[32]="";
  if (lost) {
    char digits[10];
    int n=0,i=0;
    do digits[n++]=(char) ('0'+lost%10); while (lost/=10);
    while (n) note[i++]=digits[--n];
    strcpy(&note[i]," OPL writes lost");
  }
  const char *tag[11]={"","","","","IBM PC/AT","","","","","PicoMEM",note};
  uint32_t size=0;
  for (int i=0;i<11;i++) size+=2*(strlen(tag[i])+1);

  uint32_t before=vgm_samples;
  if (!put_wait(TAIL)) return false;
  pos+=3*((vgm_samples-before+0xFFFEu)/0xFFFFu);
  uint8_t end=VGM_CMD_END;
  if (!opllog_put(&end,1)) return false;
  vgm_gd3=pos+1;

  uint32_t head[3]={0x20336447u,0x100u,size};      // "Gd3 ", version, size
  if (!opllog_put(head,sizeof(head))) return false;
  for (int i=0;i<11;i++) if (!put_text(tag[i])) return false;
  return true;
}

static void set32(uint8_t *header, uint32_t offset, uint32_t value)
{
  memcpy(&header[offset],&value,4);
}

void vgm_header(uint8_t *header, uint32_t file_size)
{
  memset(header,0,VGM_HEADER_SIZE);
  memcpy(header,"Vgm ",4);
  set32(header,0x04,file_size-0x04);
  set32(header,0x08,0x151);
  if (vgm_gd3) set32(header,0x14,vgm_gd3-0x14);
  set32(header,0x18,vgm_samples);
  set32(header,0x34,VGM_HEADER_SIZE-0x34);
  if (vgm_opl3) set32(header,0x5C,OPL3_CLOCK);
  else set32(header,0x50,OPL2_CLOCK);
}
