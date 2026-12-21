#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TMPD=${TMPDIR:-/tmp}/ftl-platform-probe
mkdir -p "$TMPD"
CXX=${CXX_PLATFORM:-clang++}
FLAGS="-std=c++20 -O2 -ffreestanding -nostdinc++ -fno-exceptions -fno-rtti -Wall -Wextra -Werror -I$ROOT"
cd "$ROOT"

if ! command -v "$CXX" >/dev/null 2>&1; then
    echo "PORT SKIP: $CXX not found"
    exit 0
fi

TARGETS="x86_64-linux-gnu aarch64-linux-gnu armv7a-linux-gnueabihf riscv64-linux-gnu aarch64-linux-android armv7a-linux-androideabi wasm32-unknown-emscripten x86_64-apple-darwin arm64-apple-darwin"

for target in $TARGETS; do
    extra=""
    case "$target" in
        *apple-darwin) extra="-mmacosx-version-min=10.15" ;;
    esac
    if $CXX --target="$target" $FLAGS $extra -DNDEBUG -fsyntax-only Tests/PortabilityProbe.cpp >$TMPD/ftl_port_${target}.log 2>&1; then
        echo "PORT target=$target status=PASS mode=freestanding"
    else
        echo "PORT target=$target status=FAIL mode=freestanding"
        head -8 "$TMPD/ftl_port_${target}.log"
        exit 1
    fi
done

if $CXX --target=aarch64-linux-gnu $FLAGS -DFTL_SYS_FREESTANDING -DFTL_ALLOC_FREESTANDING -DFTL_ENTRY_KERNEL_MODULE -D__KERNEL__ -fsyntax-only Tests/PortabilityProbe.cpp >$TMPD/ftl_port_kernel_arm64.log 2>&1; then
    echo "PORT target=aarch64-linux-kernel status=PASS mode=kernel-headers"
else
    echo "PORT target=aarch64-linux-kernel status=FAIL mode=kernel-headers"
    head -8 $TMPD/ftl_port_kernel_arm64.log
    exit 1
fi

seen_clock=""
for cxx in "$CXX" g++ clang++; do
    if ! command -v "$cxx" >/dev/null 2>&1; then
        continue
    fi
    clock_tag=$(basename "$cxx")
    case "$seen_clock" in
        *" $clock_tag "*) continue ;;
    esac
    seen_clock="$seen_clock $clock_tag "
    if "$cxx" -std=c++20 -O2 -DNDEBUG -ffreestanding -nostdinc++ -fno-exceptions -fno-rtti -DFTL_SYS_FREESTANDING -Wall -Wextra -Werror -I"$ROOT" Tests/FreestandingClockProbe.cpp -o "$TMPD/fs_clock_$clock_tag" >/dev/null 2>&1; then
        if timeout 5 "$TMPD/fs_clock_$clock_tag"; then
            echo "PORT freestanding-clock-$clock_tag status=PASS"
        else
            echo "PORT freestanding-clock-$clock_tag status=FAIL"
            exit 1
        fi
    else
        echo "PORT freestanding-clock-$clock_tag status=FAIL"
        exit 1
    fi
done
echo "PORT MATRIX PASS"
