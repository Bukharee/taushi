#!/bin/bash
set -e

INCLUDE="-I../src/core -I../src/painter -I../src/backend/cpu -I`sdl2-config --prefix`/include"
CFLAGS="$INCLUDE `sdl2-config --cflags` -Wall -std=c11 -pedantic -O3 -g"
LIBS="`sdl2-config --libs` -lm"

gcc main.c text_service.c \
  ../src/core/taushi.c ../src/core/taushi_memory.c ../src/core/taushi_cache.c \
  ../src/backend/cpu/taushi_cpu.c \
  $CFLAGS $LIBS -o taushi-demo
