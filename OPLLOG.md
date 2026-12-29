# OPL register logger

Records the OPL2/OPL3 register writes made by a DOS program, with their time, to a file on the PicoMEM MicroSD.
The PicoMEM only listens to the ISA bus: a real AdLib / Sound Blaster card must be present, and it is the one that answers and plays.
(The PicoMEM AdLib emulation is switched off while logging, then restored.)

## Use from DOS

| Command | Action |
|---|---|
| `PMINIT /opllog 1` | Start. Listens to port 388h, and to the Sound Blaster port of the `BLASTER` variable if there is one |
| `PMINIT /opllog 220` | Start, listens to 388h and to a Sound Blaster at 220h |
| `PMINIT /opllog 2` | Status: file name, buffer size and number of lost writes |
| `PMINIT /opllog 0` | Stop and close the file |
| `PMINIT /oplvgm 1` | Start, and write a VGM music file instead of a log. A port can be given as with `/opllog` |

Start the log before the program, so that the instrument setup is logged as well.
Files are `OPLLOG\OPL00001.LOG`, `OPL00002.LOG`... on the MicroSD. VGM files have the same numbering: `OPL00003.VGM`...

- On PicoMEM 1.x, EMS and PSRAM memory must be disabled: the PSRAM shares its pins with the MicroSD.
- The capture buffer holds 4096 writes, or less if the RAM is used by other functions (mainly Wifi / ne2000).
- The data is saved at least every 2 seconds. After a power cut, the file is valid but has no end record.
- Rebooting the PC closes the file.

## Log or VGM ?

A VGM file (`/oplvgm`) can be played directly by the VGM players, without conversion. Use it to get the music with no other tool.

A log (`/opllog`) is the better choice to analyse a sound driver or to prepare a music pack. A VGM file does not have:

- the exact times: they are rounded to 1/44100 s (23 us) instead of 1 us
- the place of the lost writes, only their number, in the notes of the file (GD3 tag)
- the port used by each write, and the timer registers

The capture is the same for both, so are the risk of lost writes and the buffer.

- The silence before the first note is removed, and 1 second is added after the last write.
- The file has no loop and no title. Use the VGM tools to trim, loop and tag it.
- An OPL2 (YM3812) is assumed, until the program switches the chip to OPL3 mode. The file is then for an OPL3 (YMF262),
  without the notes played before the switch.
- The first Sound Blaster Pro (2 x OPL2) is not supported.
- After a power cut, the file can be played, without the last 2 seconds or so.

## Convert a log to VGM

`tools/opllog2vgm.py` runs on the PC, with Python 3 and no other package:

`python opllog2vgm.py OPL00001.LOG` makes `OPL00001.vgm`. With `-o name.vgz` the file is compressed.

OPL2 or OPL3 is detected from the log. The silence before the first note is removed, except with `--keep-silence`.
The first Sound Blaster Pro (2 x OPL2) is not supported.

## File format, version 1

All the numbers are little-endian. A 32 byte header is followed by 8 byte records.

### Header

| Offset | Size | Content |
|---|---|---|
| 0 | 8 | `PMOPLLOG` |
| 8 | 2 | Format version: 1 |
| 10 | 2 | Header size: 32. The first record is at this offset |
| 12 | 2 | Record size: 8 |
| 14 | 2 | Sound Blaster base port (220h...), 0 if only 388h was used |
| 16 | 4 | Time units per second: 1000000 |
| 20 | 4 | Start date and time, FAT format (date in the high 16 bits). Only correct if the PicoMEM clock is set |
| 24 | 8 | Reserved: 0 |

### Records

| Offset | Size | Content |
|---|---|---|
| 0 | 4 | Time in microseconds since the start of the log, low 32 bits |
| 4 | 1 | Register number |
| 5 | 1 | Register bank: 0, or 1 for the second OPL3 register set |
| 6 | 1 | Value written |
| 7 | 1 | Type |

| Type | Meaning |
|---|---|
| 00h | Write to 388h-38Bh |
| 01h | Write to Sound Blaster port +0 to +3 |
| 02h | Write to Sound Blaster port +8 to +Bh |
| 80h | Time extension. Bytes 4-6 are bits 32 to 55 of the time, for all the next records. Until then these bits are 0. Written every 71.6 minutes |
| 81h | Writes lost at this point. Bytes 4-6 are their number |
| 82h | End of the log. The time is the total duration |

Ignore the unknown types from 80h. The time never goes backward.

### Notes for a converter

- Every data port write is logged, including the timer registers 02h, 03h and 04h (bank 0), that VGM does not need.
- Only the register number and the data are stored: selecting a register without writing to it is not logged.
- Type 01h: on Sound Blaster 1.x and 2.0 these ports are the CMS chips, not an OPL, so ignore these records.
  On the first Sound Blaster Pro (2 x OPL2), "bank 0" is the left chip, and "bank 1" the right chip.
  On Sound Blaster Pro 2 and 16 (OPL3), types 00h, 01h and 02h are all the same chip.
- A program that writes the same data to 388h and to the Sound Blaster ports appears twice.
