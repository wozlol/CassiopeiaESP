#!/bin/sh
# Tests the text editor on a computer. Usage: sh build.sh  (builds with address and undefined behaviour checks and runs)
set -e
cd "$(dirname "$0")"
mkdir -p /tmp/edtest_build
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=gnu11 -Wall -Wno-unused -DEDIT_HOST_TEST -I stub -I ../include -I ../../app_common/include -I ../../clipboard/include -o /tmp/edtest_build/edtest edit_test.c ../app_edit.c ../../app_common/app_popup.c ../../clipboard/clipboard.c
/tmp/edtest_build/edtest
