#!/bin/sh
# Builds Pitstop, puts it into ~/.local/bin and gives /pitstop to the coding agents on this computer.
# To update, run `git pull` here and then this again.
set -e
cd "$(dirname "$0")"
command -v cmake > /dev/null 2>&1 || { echo "pitstop: first install CMake 3.20 or newer and a C++20 compiler"; exit 1; }
to="${PREFIX:-$HOME/.local}"
echo "pitstop: building, this takes less than a minute"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF > /dev/null
cmake --build build --config Release > /dev/null
cmake --install build --config Release --prefix "$to" > /dev/null
"$to/bin/pitstop" plugin
"$to/bin/pitstop" --version
case ":$PATH:" in *":$to/bin:"*) ;; *) echo "pitstop: $to/bin is not on your PATH yet, so add it" ;; esac
