# Mammal Moshing

A silent ASCII town game for the cyberdeck. Catch bugs, reptiles, amphibians, small mammals and birds (mostly crows and their cousins) with a net, fish with a rod, dig up elements with a shovel, sell it all at the shop. Each of the 4 saves has its own generated town.

## Controls

| Key | Does |
|---|---|
| Arrows | Walk and turn |
| Space or Enter | Use the tool, talk, read a sign |
| Tab, 1, 2, 3 | Net, Rod, Shovel |
| Shift | Tiptoe, animals notice you later |
| b, g, e | Bag, Field Guide, Periodic Table |
| m or Esc | Menu (bag, guide, table, How to Play, text size, save and title, Mode 1) |
| Brightness key | Brighter, with Ctrl dimmer |
| Off | Saves, then sleeps |

Net: sneak up, swing at the facing side. An animal only notices you while you are moving. Stand still and crows walk over. Rod: face water within 2 cells, Space casts, Space at the `!`, then hold Space to reel and let go when the line shows the fish pulling. Shovel: the mole gives it on the first talk. Dig where the ground glints, a glint always holds an element.

## Install

Build gives `build/mammalmoshing.bin` (about 1.1 MB, a slot holds 2.5 MB). Put it in `modes` on the SD card and install it into a loader slot, or write it by cable to one slot offset (see `Firmware/README.txt`). It replaces whatever the slot held. Saves live in `/mammalmoshing/town1.sav` to `town4.sav` on the card. Without a card it plays but cannot save.

## Files

| File | Holds |
|---|---|
| `main/mm.h`, `main/mm_ui.h` | Shared types and the state the drawing reads |
| `main/mm_data.c` | Creatures with habitat, hours, seasons and a fact each, the 118 elements, villager facts, names |
| `main/mm_world.c` | Town generator: sea, rivers, ponds, forests, plaza, houses, paths that become bridges, extra bridges, reach check |
| `main/mm_sky.c` | Calendar, day length by season, sun, 8 moon phases, weather, light tint, the sky strip |
| `main/mm_game.c` | Rules: walking, net, rod fight, shovel, creatures, villagers, shop, menus |
| `main/mm_view.c` | All drawing and every screen |
| `main/mm_save.c` | Save files with checksum, temporary file then rename |
| `main/mm_esp.c` | Cyberdeck side: screen, keys, SD card, sleep |
| `host/mm_host.c` | Mac side: pictures, bot, terminal play |

## Numbers

| What | Value |
|---|---|
| Map | 128 by 64 cells, a cell is half as wide as it is tall |
| Day | 600 s real time, 12 days a season, 48 a year, 8 day moon |
| Creatures | 106 kinds, at most 72 alive, 34 on land and 16 in water are kept near the player |
| Bag | 12, 16, 20, 26, 32, 40, 50 slots, upgrades 250, 700, 1500, 3200, 6500, 12000 acorns |
| Elements | tier 1 to 5 by rarity, price 18 to 4000, glints 14 a day |
| Autosave | every 15 s when something changed, on Off, on leaving to the title or Mode 1 |
| Memory | about 100 KB static, 1.7 MB of PSRAM while a town is made, freed after |

New creatures go at the end of `SP` in `mm_data.c`. Saves count them by place in the list.

## Tests on the Mac

```
sh host/build.sh
/tmp/mmtest/mmhost shots OUTDIR [FONT]    pictures of the sky at all hours and seasons, every screen, fishing, digging
/tmp/mmtest/mmhost bot OUTDIR SECONDS SEED [START_DAY]    a bot that walks, talks, digs, fishes, nets, sells and mashes keys, then checks the save
/tmp/mmtest/mmhost fish OUTDIR    forty fishing fights with a careful player
/tmp/mmtest/mmhost dig OUTDIR     digs every glint for three days
/tmp/mmtest/mmhost census OUTDIR  which creatures are around at each hour and season
/tmp/mmtest/mmhost villagers OUTDIR    who is out and which windows are lit through a day
/tmp/mmtest/mmhost play           the game in a terminal, 80 by 26, saves in ~/.mammalmoshing
python3 host/ppm2png.py IN.ppm OUT.png 2
sh host/build_asan.sh             same with address and undefined behaviour checks
```

`host/worldcheck.c` and `host/worldview.c` generate many towns and check every door can be reached.
