#!/bin/bash
# Builds and runs test/input_test.c, with and without the settings' file.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
gcc -O2 -Wall -Wextra -shared -fPIC -o "$W/fortuan-input.so" "$H/../programs/fortuan-input.c" -ldl -lm
gcc -O2 -Wall -DPRETENDED_LIBINPUT -shared -fPIC -o "$W/libpretended.so" "$H/input_test.c"
gcc -O2 -Wall -Wno-format-extra-args -o "$W/test" "$H/input_test.c" "$W/fortuan-input.so" "$W/libpretended.so" -lm -Wl,-rpath,"$W"
FORTUAN_INPUT_FILE=$W/input "$W/test"
