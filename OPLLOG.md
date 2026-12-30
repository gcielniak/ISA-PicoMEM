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

Start the log before the program, so that the instrument setup is logged as well.
Files are `OPLLOG\OPL00001.LOG`, `OPL00002.LOG`... on the MicroSD.

- On PicoMEM 1.x, EMS and PSRAM memory must be disabled: the PSRAM shares its pins with the MicroSD.
- The capture buffer holds 4096 writes, or less if the RAM is used by other functions (mainly Wifi / ne2000).
- The data is saved at least every 2 seconds. After a power cut, the file is valid but has no end record.
- Rebooting the PC closes the file.

## Convert to VGM, file format

The [opllogger](https://github.com/gcielniak/opllogger) repository has:

- [the log file format](https://github.com/gcielniak/opllogger/blob/main/docs/log-format.md),
- [`opllog2vgm.py`](https://github.com/gcielniak/opllogger/blob/main/tools/opllog2vgm.py), which converts the logs to VGM,
- [a capture guide](https://github.com/gcielniak/opllogger/blob/main/docs/capture-guide.md).

The logger must follow that format: change both together.
