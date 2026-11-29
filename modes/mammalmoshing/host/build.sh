#!/bin/sh
# Builds the test program for the Mac. Usage: sh build.sh  (writes /tmp/mmtest/mmhost)
set -e
cd "$(dirname "$0")"
mkdir -p /tmp/mmtest
cc -O2 -g -std=c11 -Wall -Wno-unused -I stub -I ../../../components/a11_font/include -o /tmp/mmtest/mmhost mm_host.c ../main/mm_game.c ../main/mm_view.c ../main/mm_world.c ../main/mm_sky.c ../main/mm_data.c ../main/mm_save.c ../../../components/a11_font/a11_font.c ../../../components/a11_font/a11_font_data.c -lm
cc -O1 -std=c11 -o /tmp/mmtest/worldcheck worldcheck.c ../main/mm_world.c ../main/mm_data.c -lm
cc -O1 -std=c11 -o /tmp/mmtest/worldview worldview.c ../main/mm_world.c ../main/mm_data.c -lm
