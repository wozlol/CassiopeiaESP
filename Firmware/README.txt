CassiopeiaESP firmware, TEST BUILD.

What this is: the loader and three programs for the ESP32-S3 board in the Casio A-11 handheld, with the bootloader and the partition table. Mode 1 is the terminal with the web admin page, the Library is the reader, media viewer and file manager, Asciiroids III is a 3D text space game.
Version 0.5.72, tag v0.5.72. mode1.bin is from 0.5.72, the other files are from earlier versions. asciiroids-iii.bin is from 0.5.71. loader.bin, mode1.bin and library.bin are from 0.5.68. bootloader.bin and partition-table.bin are unchanged from the earlier build a363d23.
Tested: NOT fully tested on hardware. Seen working: Mode 1 starts, the web page answers over the home Wi-Fi by its number and takes uploads to the SD card with no code. Built but not yet seen working on hardware: the Library program, the picture zoom in Media and Files, the status line, the version number display, the Files screens, wozlol.local, installing a program from the web page, the Tailscale name, the Ask for a code switch, the restart between Mode 1 and the Library. Asciiroids III is built and its game logic ran on a computer with stand-in hardware, it has not run on the handheld. Treat them as test builds.

How to flash, from this folder, with the USB cable plugged in. Find your port first, on a Mac it looks like /dev/cu.usbmodem1101.

First time, everything at once:
  python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x0 bootloader.bin 0x8000 partition-table.bin 0x20000 loader.bin 0x120000 mode1.bin 0x3a0000 library.bin
  python -m esptool --chip esp32s3 -p PORT erase-region 0xf000 0x2000

One program later, for example the Library:
  python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x3a0000 library.bin

Slots: loader 0x20000, slot 1 Mode 1 0x120000, slot 2 Library 0x3a0000, slot 3 Asciiroids III 0x620000, slot 4 (0x8a0000) is free. Your Wi-Fi, saved computers and key are kept when you flash a program.
Asciiroids III over Wi-Fi: open the Mode 1 web page, upload asciiroids-iii.bin into the modes folder, then install it into slot 3. Open it from the loader. Controls (K on the title or pause screen opens the keys list, where one key at a time can be changed): arrows steer, A or / roll left, D or Caps roll right, W or \ or Tab throttle up, S or ' or Shift throttle down, Z or Backspace throttle zero, B boost, Space or Enter fire, F auto fire, P pause, C crosshair (full, plus only, none), Esc back to Mode 1, Brightness key brighter, Ctrl with it dimmer.
Full instructions are in the README at the top of this repository.
