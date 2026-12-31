# OPL register logger

Records the OPL2/OPL3 register writes made by a DOS program, with their time, to a file on the PicoMEM MicroSD.
The PicoMEM only listens to the ISA bus: a real AdLib / Sound Blaster card must be present, and it is the one that answers and plays.
If the PicoMEM AdLib emulation is on, it plays the music as well, but never answers the port reads while logging.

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

## Sound while logging

The logger runs next to the AdLib emulation, which is the sound switch: `PMINIT /adlib 1` to hear the music
on the PicoMEM audio output while logging, `PMINIT /adlib 0` to log without sound. `/opllog 2` shows `Sound on`.

- The audio output must be enabled in the PicoMEM setup. PicoMEM 1.x boards without a DAC need a PCM5102 I2S module.
- When not logging, the AdLib emulation answers port 388h as usual. With a real card in the PC, switch it on before
  the log and off after it.
- Switch it on before starting the program, to have the instrument setup.
- The sound comes from the captured writes, a few ms later. The capture and its times are the same with and without sound.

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

## Convert a log to VGM, file format

The [opllogger](https://github.com/gcielniak/opllogger) repository has:

- [the log file format](https://github.com/gcielniak/opllogger/blob/main/docs/log-format.md),
- [`opllog2vgm.py`](https://github.com/gcielniak/opllogger/blob/main/tools/opllog2vgm.py), which converts the logs to VGM,
- [a capture guide](https://github.com/gcielniak/opllogger/blob/main/docs/capture-guide.md).

The logger must follow that format: change both together.
