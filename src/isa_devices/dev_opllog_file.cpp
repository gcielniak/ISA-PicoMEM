/* OPL register logger: log file and commands. See dev_opllog.h and OPLLOG.md
   Runs on core 0 only. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "ff.h"
#include "../pm_debug.h"
#include "../pm_gvars.h"
#include "pm_defines.h"
#include "pmdev.h"
#include "dev_memory.h"
#include "dev_audiomix.h"
#include "dev_opllog.h"
#include "dev_opllog_vgm.h"

#define OUT_RECORDS 256u
#define OUT_SIZE    2048u           // 4 sectors per SD write
#define SYNC_US     2000000u        // Maximum time before the data is safe on the SD
#define RING_MAX    4096u           // Capture buffer, in 32 bit words
#define RING_MIN    1024u
#define RAM_RESERVE 3072u           // Free RAM to leave for the rest of the firmware

typedef struct {
  uint32_t time_us;                 // Low 32 bits of the time
  uint8_t  data[3];                 // Register, bank, value or a 24 bit number
  uint8_t  type;                    // REC_ value, or the source port of the write (0-2)
} opllog_rec_t;

#define REC_TIMEHIGH 0x80
#define REC_LOST     0x81
#define REC_END      0x82

typedef struct {
  char     magic[8];
  uint16_t version;
  uint16_t header_size;
  uint16_t record_size;
  uint16_t sb_port;
  uint32_t tick_hz;
  uint32_t fat_time;
  uint8_t  reserved[8];
} opllog_hdr_t;

static_assert(sizeof(opllog_rec_t)==8 && sizeof(opllog_hdr_t)==32 && OUT_RECORDS*8==OUT_SIZE, "log file format");

static FIL           log_file;
static uint8_t      *out;           // Data to write. Followed by the capture buffer, then the VGM registers
static uint32_t      out_nb;        // Number of bytes in "out"
static uint32_t      out_saved;     // Number of bytes of "out" already on the SD
static bool          vgm;           // Write a VGM file and not a log
static bool          sound;         // Play what is logged
static uint32_t      buffer_size;   // Capture buffer, in 32 bit words
static uint32_t      time_high;
static uint32_t      sync_time;
static uint32_t      lost_total;
static uint16_t      file_nb;
static uint8_t       log_status=OPLLOG_STOPPED;

// malloc() of the Pico SDK stops the firmware when out of RAM. This is the original one.
extern "C" void *__real_malloc(size_t size);

static bool alloc_buffers()
{
  for (buffer_size=RING_MAX; buffer_size>=RING_MIN; buffer_size/=2) {
    out=(uint8_t *) __real_malloc(OUT_SIZE+buffer_size*sizeof(uint32_t)+(vgm ? VGM_REGS : 0));
    if (!out) continue;
    void *reserve=__real_malloc(RAM_RESERVE);
    if (reserve) { free(reserve); return true; }
    free(out);
    out=NULL;
  }
  buffer_size=0;
  return false;
}

static void free_buffers()
{
  free(out);
  out=NULL;
}

// Write the data that is not yet on the SD. A partly filled buffer is written again
// when complete, so that the file position always stays aligned on the buffer size.
static bool write_out()
{
  UINT bw;
  UINT size=out_nb;

  if (out_nb==out_saved) return f_sync(&log_file)==FR_OK;
  if (f_write(&log_file,out,size,&bw)!=FR_OK || bw!=size) return false;
  if (out_nb==OUT_SIZE) {
    out_nb=0;
    out_saved=0;
    return true;
  }
  out_saved=out_nb;
  if (f_sync(&log_file)!=FR_OK) return false;
  return f_lseek(&log_file,f_tell(&log_file)-size)==FR_OK;
}

bool opllog_put(const void *data, uint32_t size)
{
  const uint8_t *src=(const uint8_t *) data;
  while (size--) {
    out[out_nb++]=*src++;
    if (out_nb==OUT_SIZE && !write_out()) return false;
  }
  return true;
}

// The VGM header has the length of the file, so it is written again each time
static bool write_vgm_header(uint32_t file_size)
{
  UINT bw;
  uint8_t header[VGM_HEADER_SIZE];
  FSIZE_t pos=f_tell(&log_file);

  vgm_header(header,file_size);
  if (pos==0) memcpy(out,header,VGM_HEADER_SIZE);    // Still in the buffer
  return f_lseek(&log_file,0)==FR_OK
      && f_write(&log_file,header,VGM_HEADER_SIZE,&bw)==FR_OK && bw==VGM_HEADER_SIZE
      && f_lseek(&log_file,pos)==FR_OK;
}

// Save a complete VGM file, that can be played after a power cut. The logging then continues
// from the same position, over the end command.
static bool save_vgm()
{
  UINT bw;
  FSIZE_t pos=f_tell(&log_file);

  if (out_saved && out_nb==out_saved) return true;   // Nothing new
  out[out_nb]=VGM_CMD_END;                           // "out" is never full here
  if (f_write(&log_file,out,out_nb+1,&bw)!=FR_OK || bw!=out_nb+1) return false;
  if (f_lseek(&log_file,pos)!=FR_OK) return false;
  out_saved=out_nb;
  return write_vgm_header((uint32_t) pos+out_nb+1) && f_sync(&log_file)==FR_OK;
}

static bool end_vgm()
{
  if (!vgm_end((uint32_t) f_tell(&log_file)+out_nb,lost_total)) return false;
  uint32_t size=(uint32_t) f_tell(&log_file)+out_nb;
  return write_out() && write_vgm_header(size);
}

static bool add_record(uint64_t time, uint8_t type, uint8_t d0, uint8_t d1, uint8_t d2)
{
  // The time of a record is 32 bit only, tell when the high part changes
  uint32_t high=(uint32_t) (time>>32);
  if (high!=time_high) {
    time_high=high;
    if (!add_record(time,REC_TIMEHIGH,(uint8_t) high,(uint8_t) (high>>8),(uint8_t) (high>>16))) return false;
  }
  opllog_rec_t r={(uint32_t) time,{d0,d1,d2},type};
  return opllog_put(&r,sizeof(r));
}

static bool add_lost(uint64_t time, uint32_t nb)
{
  lost_total+=nb;
  if (vgm) return true;                              // Written at the end of the file
  if (nb>0xFFFFFF) nb=0xFFFFFF;
  return add_record(time,REC_LOST,(uint8_t) nb,(uint8_t) (nb>>8),(uint8_t) (nb>>16));
}

// Move the captured events to the file. At most one full buffer, to not block the other tasks
static bool drain(uint32_t max)
{
  opl_event_t ev;
  while (max-- && dev_opllog_read(&ev)) {
    bool ok=ev.lost ? add_lost(ev.time_us,ev.lost)
          : vgm     ? vgm_event(&ev)
                    : add_record(ev.time_us,ev.source,(uint8_t) ev.reg,(uint8_t) (ev.reg>>8),ev.value);
    if (!ok) return false;
  }
  return true;
}

// Return the N of a OPLN.LOG or OPLN.VGM file name, or 0
static uint32_t file_number(const char *name)
{
  uint32_t nb=0;
  if (strncasecmp(name,"OPL",3)) return 0;
  for (name+=3; *name>='0' && *name<='9' && nb<100000; name++) nb=nb*10+(*name-'0');
  return (strcasecmp(name,".LOG") && strcasecmp(name,".VGM")) ? 0 : nb;
}

static bool create_file(uint16_t sb_port)
{
  FILINFO fno;
  DIR dir;
  char name[32];
  uint32_t last=0;

  FRESULT fr=f_mkdir("0:/OPLLOG");
  if (fr!=FR_OK && fr!=FR_EXIST) return false;

  if (f_opendir(&dir,"0:/OPLLOG")!=FR_OK) return false;
  while ((fr=f_readdir(&dir,&fno))==FR_OK && fno.fname[0]) {
    uint32_t nb=file_number(fno.fname);
    if (nb>last) last=nb;
  }
  f_closedir(&dir);
  if (fr!=FR_OK || last>=65535) return false;

  file_nb=(uint16_t) (last+1);
  sprintf(name,"0:/OPLLOG/OPL%05u.%s",(unsigned) file_nb,vgm ? "VGM" : "LOG");
  if (f_open(&log_file,name,FA_WRITE|FA_CREATE_NEW)!=FR_OK) return false;

  out_saved=0;
  if (vgm) {
    vgm_start(&out[OUT_SIZE+buffer_size*sizeof(uint32_t)]);
    out_nb=VGM_HEADER_SIZE;
    if (save_vgm()) return true;
    f_close(&log_file);
    return false;
  }

  opllog_hdr_t *hdr=(opllog_hdr_t *) out;      // The header takes the place of the first 4 records
  memset(hdr,0,sizeof(*hdr));
  memcpy(hdr->magic,"PMOPLLOG",8);
  hdr->version=1;
  hdr->header_size=sizeof(opllog_hdr_t);
  hdr->record_size=sizeof(opllog_rec_t);
  hdr->sb_port=sb_port;
  hdr->tick_hz=1000000;
  hdr->fat_time=get_fattime();
  out_nb=sizeof(opllog_hdr_t);
  if (write_out()) return true;
  f_close(&log_file);
  return false;
}

static uint8_t start(uint16_t sb_port, bool to_vgm)
{
  if (dev_opllog_active) return OPLLOG_RUNNING;
  vgm=to_vgm;
  lost_total=0;

#if USE_SPI_PSRAM
  // The SD is used at any time while logging, and the PSRAM can't be read during this time
  for (int i=0;i<MEM_T_Size;i++)
    if (MEM_Index_T[i]==MEM_PSRAM || MEM_Index_T[i]==MEM_EMS) return OPLLOG_ERR_PSRAM;
#endif

  if (!alloc_buffers()) return OPLLOG_ERR_RAM;

  uint8_t res=OPLLOG_ERR_SD;
  if (PM_EnableSD() && create_file(sb_port)) {
    time_high=0;
    sync_time=time_us_32();
    if (dev_opllog_capture_start(sb_port,(uint32_t *) &out[OUT_SIZE],buffer_size,sound && dev_audiomix_isactive())) {
      res=OPLLOG_RUNNING;
    } else {
      f_close(&log_file);
      res=OPLLOG_ERR_PORT;
    }
  }
  PM_PICO_EnablePSRAM();
  if (res!=OPLLOG_RUNNING) free_buffers();
  PM_INFO("[OPLLOG] Start %u, SB port %x: %u\n",(unsigned) file_nb,sb_port,res);
  return res;
}

void dev_opllog_stop()
{
  if (!dev_opllog_active) return;

  dev_opllog_capture_stop();
  uint64_t end_time=dev_opllog_time();
  PM_EnableSD();
  bool ok=drain(UINT32_MAX);
  uint32_t lost=dev_opllog_lost_pending();      // Lost after the last logged write
  if (ok && lost) ok=add_lost(end_time,lost);
  if (ok) ok=vgm ? end_vgm() : (add_record(end_time,REC_END,0,0,0) && write_out());
  if (f_close(&log_file)!=FR_OK) ok=false;
  PM_PICO_EnablePSRAM();
  free_buffers();
  log_status=ok ? OPLLOG_STOPPED : OPLLOG_ERR_WRITE;
  PM_INFO("[OPLLOG] Stop: %u, %u lost\n",log_status,(unsigned) lost_total);
}

void dev_opllog_update()
{
  if (!dev_opllog_active) return;
  dev_opllog_play();       // Also here, to start the mixing again after a silence

  // Wait to have enough for a full buffer, except if the last sync is too old
  bool do_sync=(time_us_32()-sync_time)>=SYNC_US;
  if (!do_sync && dev_opllog_pending()<OUT_RECORDS) return;

  PM_EnableSD();
  bool ok=drain(OUT_RECORDS);
  if (ok && do_sync) {
    ok=vgm ? save_vgm() : write_out();
    sync_time=time_us_32();
  }
  if (!ok) {
    PM_ERROR("[OPLLOG] SD write error\n");
    dev_opllog_capture_stop();
    f_close(&log_file);
    free_buffers();
    log_status=OPLLOG_ERR_WRITE;
  }
  PM_PICO_EnablePSRAM();
}

uint16_t dev_opllog_cmd(uint16_t arg)
{
  bool to_vgm=(arg & OPLLOG_ARG_VGM)!=0;
  arg&=~OPLLOG_ARG_VGM;
  if (to_vgm && arg!=OPLLOG_ARG_START && arg<0x210) return OPLLOG_ERR_ARG;
  switch (arg) {
    case OPLLOG_ARG_STOP   : dev_opllog_stop();
                             break;
    case OPLLOG_ARG_START  : log_status=start(0,to_vgm);
                             break;
    case OPLLOG_ARG_STATUS : break;
    case OPLLOG_ARG_LOST   : return lost_total>0xFFFF ? 0xFFFF : (uint16_t) lost_total;
    case OPLLOG_ARG_FILENB : return file_nb;
    case OPLLOG_ARG_BUFFER : return (uint16_t) buffer_size;
    case OPLLOG_ARG_FORMAT : return vgm ? 1 : 0;
    case OPLLOG_ARG_MUTE   : sound=false;
                             dev_opllog_mute();
                             return 0;
    case OPLLOG_ARG_SOUND  : if (!dev_audiomix_isactive()) return OPLLOG_ERR_AUDIO;
                             dev_opllog_sound_init();
                             sound=true;
                             return 1;
    case OPLLOG_ARG_PLAYING: return dev_opllog_playing() ? 1 : 0;
    default :
         if (arg<0x210 || arg>0x280 || (arg&0x0F)) return OPLLOG_ERR_ARG;
         log_status=start(arg,to_vgm);
  }
  return log_status;
}
