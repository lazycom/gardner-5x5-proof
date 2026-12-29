#!/bin/sh
# Usage: ./build.sh name   (name.cpp -> bin/name)
# Uses the compiler installed into tools/ (see README.md) or, if it is absent, $CXX.
cd "$(dirname "$0")" && mkdir -p bin
if [ -x tools/ziglang/zig ]; then
  export ZIG_GLOBAL_CACHE_DIR="$PWD/tools/cache" ZIG_LOCAL_CACHE_DIR="$PWD/tools/cache"
  exec tools/ziglang/zig c++ -std=c++20 -O3 -march=native -Wall -Wextra "$1.cpp" -o "bin/$1"
fi
exec ${CXX:-c++} -std=c++20 -O3 -march=native -Wall -Wextra -pthread "$1.cpp" -o "bin/$1"
