#!/bin/bash
# Compile both endpoint images into build/.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"

CFLAGS="${CFLAGS:--std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra}"
INCS="-I$ROOT/application \
      -I$ROOT/application/udp_test_link \
      -I$ROOT/ports \
      -I$ROOT/sm_link \
      -I$ROOT/bsp \
      -I$ROOT/3rd_party/sst/include \
      -I$ROOT/3rd_party/sst/ports/posix \
      -I$ROOT/3rd_party/sst/3rd_party/sm_hsm/include \
      -I$ROOT/3rd_party/hdlc/include \
      -I$ROOT/3rd_party/hdlc/ports"

SRCS="$ROOT/application/main.c \
      $ROOT/application/comm_broker.c \
      $ROOT/application/comm_msg.c \
      $ROOT/application/udp_test_link/udp_link.c \
      $ROOT/bsp/bsp.c \
      $ROOT/sm_link/*.c \
      $ROOT/3rd_party/sst/src/*.c \
      $ROOT/3rd_party/sst/ports/posix/sst_port.c \
      $ROOT/3rd_party/sst/3rd_party/sm_hsm/src/sm_hsm.c \
      $ROOT/3rd_party/hdlc/src/*.c"

build() {
    local preset="$1" out="$2"
    printf 'build: %s (preset %s)\n' "$(basename "$out")" "$preset"
    # shellcheck disable=SC2086
    gcc $CFLAGS $INCS -I"$ROOT/bsp/config/$preset" -o "$out" $SRCS -lpthread
}

mkdir -p "$BUILD"
build local  "$BUILD/sml_local"
build remote "$BUILD/sml_remote"
printf 'build: done -> %s\n' "$BUILD"
