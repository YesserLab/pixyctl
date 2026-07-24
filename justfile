# pixyctl build recipes

cxx      := "clang++"
std      := "-std=c++23"
warn     := "-Wall -Wextra"
# Aggressive, portable release optimization. -O3 + full LTO, with per-function/data sections that
# the linker then garbage-collects; NDEBUG drops asserts. (No -march=native: packages must run on
# any x86-64 host.) LTO objects go into the archive with llvm-ar so their bitcode links cleanly.
opt      := "-O3 -flto -ffunction-sections -fdata-sections -fno-plt -DNDEBUG"
ldopt    := "-fuse-ld=lld -flto -Wl,--gc-sections -Wl,-O2 -Wl,--as-needed -s"
ar       := "llvm-ar"
sdtraydir := "third_party/sdtray"
incs     := "-Isrc -I" + sdtraydir + "/lib/include -I" + sdtraydir + "/third_party"
sdbus    := `pkg-config --cflags --libs libsystemd`
threads  := "-pthread"
builddir := "build"
version  := "1.0.0"

# List the available recipes.
default:
    @just --list

# Build the vendored sdtray static library from the submodule.
lib:
    mkdir -p {{builddir}}
    {{cxx}} {{std}} {{warn}} {{opt}} {{threads}} {{incs}} -c {{sdtraydir}}/lib/Tray.cpp -o {{builddir}}/Tray.o
    {{cxx}} {{std}} {{opt}} {{incs}} -w -c {{sdtraydir}}/lib/StbImage.cpp -o {{builddir}}/StbImage.o
    {{ar}} rcs {{builddir}}/libsdtray.a {{builddir}}/Tray.o {{builddir}}/StbImage.o

# Build the pixyctl tray application into build/pixyctl.
build: lib
    {{cxx}} {{std}} {{warn}} {{opt}} {{threads}} {{incs}} src/Camera.cpp src/Main.cpp \
        -o {{builddir}}/pixyctl {{builddir}}/libsdtray.a {{sdbus}} {{ldopt}}

# Build and run the application.
run: build
    ./{{builddir}}/pixyctl

# Stage the app, desktop entry and udev rule into DESTDIR (for packaging or a manual install).
# e.g. `just stage /` for a system install, or `just stage build/root` for nfpm.
stage destdir: build
    #!/usr/bin/env bash
    set -euo pipefail
    d="{{destdir}}"
    install -Dm755 {{builddir}}/pixyctl              "$d/usr/bin/pixyctl"
    install -Dm644 packaging/pixyctl.desktop         "$d/usr/share/applications/pixyctl.desktop"
    install -Dm644 packaging/70-pixyctl.rules        "$d/usr/lib/udev/rules.d/70-pixyctl.rules"
    echo "staged pixyctl into $d"

# Build distro packages (deb, rpm, archlinux) into dist/ with nfpm.
package: build
    #!/usr/bin/env bash
    set -euo pipefail
    mkdir -p {{builddir}} dist
    export VERSION="{{version}}"
    for pkg in deb rpm archlinux; do
        nfpm package --packager "$pkg" --config nfpm.yaml --target dist/
    done
    echo "packages written to dist/"
    ls -1 dist/

# Generate compile_commands.json for clangd.
compdb:
    #!/usr/bin/env bash
    set -euo pipefail
    dir="$(pwd)"
    flags="{{std}} {{warn}} {{threads}} {{incs}}"
    {
      echo '['
      for f in src/Camera.cpp src/Main.cpp; do
        printf '  {"directory": "%s", "file": "%s/%s", "command": "%s %s -c %s"},\n' \
          "$dir" "$dir" "$f" "{{cxx}}" "$flags" "$f"
      done | sed '$ s/,$//'
      echo ']'
    } > compile_commands.json
    echo "wrote compile_commands.json"

# Format all sources in place.
format:
    clang-format -i src/Camera.cpp src/Camera.hpp src/Main.cpp

# Remove build artifacts.
clean:
    rm -rf {{builddir}} dist
