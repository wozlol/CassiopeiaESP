# Mammal Moshing

A silent ASCII town game for the cyberdeck. Catch bugs, reptiles, amphibians, small mammals and birds (mostly crows and their cousins) with a net, fish with a rod, dig up elements with a shovel, sell it all at the shop. Each of the 4 saves has its own generated town.

## Controls

| Key | Does |
|---|---|
| Arrows | Walk and turn |
| Space or Enter | Use the tool, talk, read a sign |
| Ctrl, 1, 2, 3 | Net, Rod, Shovel. Ctrl pressed and let go on its own picks the next tool. The top and bottom show for a moment so you see which tool you hold, even over a message |
| Shift, Caps Lock | Tiptoe, animals notice you later. Caps Lock keeps tiptoe on until pressed again, it is not saved |
| Tab, b, g, e | Bag (Tab or b, Tab again closes it), Field Guide, Periodic Table |
| Esc | Shows the top and bottom until you move again, they are normally away. Esc again opens the menu. A rod line in the water is reeled in first |
| m | Menu (bag, guide, table, How to Play, text size, save and title, Mode 1) |
| x | Stretch the Magic Bag, normal, double, four times |
| Space at the boat | Face the boat on the beach and press Space to sail to a magic island |
| Brightness key | Brighter, with Ctrl dimmer. The back light LED stays at its dimmest setting whatever the screen brightness is |
| Off | Saves, then sleeps |

Top and bottom: the date, weather, acorns and bag size at the top and the tools at the bottom are away while you play. A message shows on the bottom row by itself and goes away again. Esc shows both and they stay until you walk.

Magic Bag: 5000 acorns at the shop (key w in the shop). It doubles or quadruples the bag you already have, the bag upgrades still count. Press x anywhere in the town or in the bag screen. Going smaller stops at the first size the contents still fit in.

Magic islands: a boat floats beside the beach nearest the plaza. Face it and press Space for three islands, new every time, out of five kinds (coral reef, volcano, frozen, jungle, desert). The trip takes 2.4 seconds each way. An island is about 50 cells wide, has 12 glints that always hold an element, two creatures that live nowhere else and more of the rare creatures of its kind. Its favorite eight elements turn up most. There is no shop and no villager on an island. Sail home from the island's boat. Islands are made when you arrive and are never saved. What is in your bag is saved, and a save made while away puts you back on the home beach at the boat.

Game houses: two houses near the plaza, a starfield one for Asciiroids III and a letter tile one for Scrabtris. Face the door and press Space, answer Go in. The town is saved, then the cyberdeck restarts into that program. If the program is not in a slot a message says nobody is home. Each program's own Esc returns to Mode 1.

Walking: bushes and small rocks are walked over, trees, boulders, stumps, lamp posts and houses block. The generator takes away any tree, boulder, stump or lamp post that would shut a narrow way, such as a beach strip, so every piece of ground stays reachable. A roof that rises above the top of the ground view is drawn over the sky.

Net: sneak up, swing at the facing side. An animal only notices you while you are moving. Stand still and crows walk over. Rod: face water within 2 cells, Space casts, Space at the `!`, then hold Space to reel and let go when the line shows the fish pulling. Shovel: the mole gives it on the first talk. Dig where the ground glints, a glint always holds an element.

## Install

Build gives `build/mammalmoshing.bin` (about 1.1 MB, a slot holds 2.5 MB). Put it in `modes` on the SD card and install it into a loader slot, or write it by cable to one slot offset (see `Firmware/README.txt`). It replaces whatever the slot held. Saves live in `/mammalmoshing/town1.sav` to `town4.sav` on the card. Older saves load, the Magic Bag fields are added at the end of the file. Without a card it plays but cannot save.

## Files

| File | Holds |
|---|---|
| `main/mm.h`, `main/mm_ui.h` | Shared types and the state the drawing reads |
| `main/mm_data.c` | Creatures with habitat, hours, seasons and a fact each, the 118 elements, villager facts, names |
| `main/mm_world.c` | Town generator: sea, rivers, ponds, forests, plaza, houses, paths that become bridges, extra bridges, reach check, the boat. Also the magic island generator |
| `main/mm_sky.c` | Calendar, day length by season, sun, 8 moon phases, weather, light tint, the sky strip |
| `main/mm_game.c` | Rules: walking, net, rod fight, shovel, creatures, villagers, shop, menus |
| `main/mm_view.c` | All drawing and every screen |
| `main/mm_save.c` | Save files with checksum, temporary file then rename |
| `main/mm_esp.c` | Cyberdeck side: screen, keys, SD card, sleep |
| `host/mm_host.c` | Mac side: pictures, bot, terminal play |
| `host/pinchcheck.c` | Counts objects that shut a narrow way, 0 in 200 towns |

## Numbers

| What | Value |
|---|---|
| Map | 128 by 64 cells, a cell is half as wide as it is tall |
| Day | 600 s real time, 12 days a season, 48 a year, 8 day moon |
| Creatures | 116 kinds (10 only on islands), at most 72 alive, 34 on land and 16 in water are kept near the player |
| Bag | 12, 16, 20, 26, 32, 40, 50 slots, upgrades 250, 700, 1500, 3200, 6500, 12000 acorns. Magic Bag 5000 acorns, times 1, 2 or 4 |
| Island | 5 kinds, 3 offered per trip, 12 glints, 2.4 s sail, 10 island creatures priced 1500 to 3200 |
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
