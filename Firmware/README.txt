CassiopeiaESP firmware, TEST BUILD.

What this is: the loader and three programs for the ESP32-S3 board in the Casio A-11 handheld, with the bootloader and the partition table. Mode 1 is the terminal with the web admin page, the Library is the reader, media viewer and file manager, Asciiroids III is a 3D text space game, Duskfall is a slow falling-block game with letters and words.
Version 0.5.74, tag v0.5.74. asciiroids-iii.bin is from 0.5.79, mode1.bin is from 0.5.76, loader.bin and library.bin are from 0.5.68. bootloader.bin and partition-table.bin are unchanged from the earlier build a363d23.
Tested: NOT fully tested on hardware. Seen working: Mode 1 starts, the web page answers over the home Wi-Fi by its number and takes uploads to the SD card with no code. Built but not yet seen working on hardware: the Library program, the picture zoom in Media and Files, the status line, the version number display, the Files screens, wozlol.local, installing a program from the web page, the Tailscale name, the Ask for a code switch, the restart between Mode 1 and the Library. Asciiroids III is built and its game logic ran on a computer with stand-in hardware, it has not run on the handheld. duskfall.bin is 0.5.80, TEST BUILD. It ran on a computer with stand-in hardware, and version 0.5.72 of it has run on the handheld. The new keys, menu, climates and cloth panels have not.
Treat them as test builds.

How to flash, from this folder, with the USB cable plugged in. Find your port first, on a Mac it looks like /dev/cu.usbmodem1101.

First time, everything at once:
  python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x0 bootloader.bin 0x8000 partition-table.bin 0x20000 loader.bin 0x120000 mode1.bin 0x3a0000 library.bin
  python -m esptool --chip esp32s3 -p PORT erase-region 0xf000 0x2000

One program later, for example the Library:
  python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x3a0000 library.bin

Slots: loader 0x20000, slot 1 Mode 1 0x120000, slot 2 Library 0x3a0000, slot 3 Asciiroids III 0x620000, slot 4 Duskfall 0x8a0000. Your Wi-Fi, saved computers and key are kept when you flash a program.
Asciiroids III over Wi-Fi: open the Mode 1 web page, upload asciiroids-iii.bin into the modes folder, then install it into slot 3. Open it from the loader. Controls (K on the title or pause screen opens the keys list, where one key at a time can be changed): arrows steer, A or / roll left, D or Caps roll right, W or \ or Tab throttle up, S or ' or Shift throttle down, Z or Backspace throttle zero, B or Ctrl boost, Space or Enter fire, F auto fire, P pause, C crosshair (full, plus only, none), Esc back to Mode 1, Brightness key brighter, Ctrl with it dimmer.
Duskfall over Wi-Fi: upload duskfall.bin the same way and install it into slot 4. Or by cable: python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x8a0000 duskfall.bin. Controls: Left and Right move (hold to repeat), Up or X turn clockwise, Z turn the other way, Down drops faster (let go and press again for the next piece), Space or P pause, Esc game menu (Resume, every setting below, New game, Mode 1), Brightness key brighter, Ctrl with it dimmer, Off key sleeps. On the title screen Up and Down pick a line, Left and Right change Width (4 to 14, starts at 4), Words (off, 3, 4 or 5 letters and longer) Speed (how much the fall speeds up each level: Off, Gentle, Normal, Fast), Min blocks and Max blocks (1 to 6, the smallest and biggest piece), Bombs (None, Rare, Normal, Often), Spelled (pieces that arrive spelling a word: None, Sometimes, Often) and Landing hint (On or Off), Enter plays. A row of letters across or down that spells a word clears like a line.
Full instructions are in the README at the top of this repository.
