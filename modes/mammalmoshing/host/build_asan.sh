#!/bin/sh
# Same as build.sh but with address and undefined behaviour checks. Writes /tmp/mmtest/mmhost_asan
set -e
cd "$(dirname "$0")"
mkdir -p /tmp/mmtest
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c11 -Wall -Wno-unused -I stub -I ../../../components/a11_font/include -o /tmp/mmtest/mmhost_asan mm_host.c ../main/mm_game.c ../main/mm_view.c ../main/mm_world.c ../main/mm_sky.c ../main/mm_data.c ../main/mm_save.c ../../../components/a11_font/a11_font.c ../../../components/a11_font/a11_font_data.c -lm
