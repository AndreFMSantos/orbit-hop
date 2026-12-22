#!/usr/bin/env bash
# Checks what building, testing, fetching the data and running orbit-hop need, and says how to install what is missing.
#   code/tools/check_deps.sh        exit 0 when everything required is there, 1 otherwise
# Required: CMake 3.22+ with make or ninja, git (CMake fetches the pinned dependencies, the Vulkan headers among them, on the first configure), C and
# C++20 compilers, glslc, the Vulkan loader,
# on Linux the X11 and Wayland development files GLFW builds against, and curl + tar + sha256sum (or shasum) for tools/fetch_data.sh.
# Checked but not required: a Vulkan 1.3 device (vulkaninfo), the Khronos validation layers (--selftest), ffmpeg (--video), uv (only to rebuild
# the data from the upstream sources), ImageMagick (only when the 16K/43K Earth maps are cut without uv).
# Package names were tested on Arch Linux and Ubuntu 24.04; the Fedora and Homebrew names are given as a hint.
set -uo pipefail

os=linux; distro=unknown
if [ "$(uname -s)" = Darwin ]; then os=mac; distro=brew
elif [ -r /etc/os-release ]; then
  # shellcheck disable=SC1091
  . /etc/os-release
  case " ${ID:-} ${ID_LIKE:-} " in
    *" arch "*) distro=arch ;;
    *" debian "*|*" ubuntu "*) distro=debian ;;
    *" fedora "*|*" rhel "*) distro=fedora ;;
  esac
fi

missing=0; warned=0
ok()   { printf '  ok       %-24s %s\n' "$1" "$2"; }
# hint <arch> <debian> <fedora> <brew>: the install command for this system
hint() {
  case $distro in
    arch) [ -n "$1" ] && echo "sudo pacman -S --needed $1" ;;
    debian) [ -n "$2" ] && echo "sudo apt install $2" ;;
    fedora) [ -n "$3" ] && echo "sudo dnf install $3" ;;
    brew) [ -n "$4" ] && echo "brew install $4" ;;
    *) echo "install: $2 (Debian names)" ;;
  esac
}
need() { printf '  MISSING  %-24s %s\n' "$1" "$2"; missing=$((missing + 1)); }
want() { printf '  warning  %-24s %s\n' "$1" "$2"; warned=$((warned + 1)); }
has() { command -v "$1" >/dev/null 2>&1; }
# version_ge A B: A >= B for dotted versions
version_ge() { [ "$(printf '%s\n%s\n' "$2" "$1" | sort -V | head -n1)" = "$2" ]; }

tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

echo "Build"
if has cmake; then
  v=$(cmake --version | head -n1 | awk '{print $3}')
  if version_ge "$v" 3.22; then ok cmake "$v"; else need cmake "$v is older than 3.22: $(hint cmake cmake cmake cmake)"; fi
else need cmake "$(hint cmake cmake cmake cmake)"; fi
if has ninja; then ok "build tool" "ninja $(ninja --version)"
elif has make; then ok "build tool" "make ($(make --version | head -n1))"
else need "build tool" "make or ninja: $(hint make make make make)"; fi
if has git; then ok git "$(git --version | awk '{print $3}')"; else need git "$(hint git git git git)"; fi
cc_=${CC:-}
[ -n "$cc_" ] || for c in cc gcc clang; do has "$c" && { cc_=$c; break; }; done
if [ -n "$cc_" ] && printf 'int main(void) { return 0; }\n' >"$tmp/t.c" && "$cc_" "$tmp/t.c" -o "$tmp/tc" 2>/dev/null; then ok "C compiler" "$cc_"
else need "C compiler" "$(hint gcc gcc gcc '') (macOS: xcode-select --install)"; fi
cxx=${CXX:-}
[ -n "$cxx" ] || for c in c++ g++ clang++; do has "$c" && { cxx=$c; break; }; done
if [ -z "$cxx" ]; then need "C++20 compiler" "$(hint gcc g++ gcc-c++ '') (macOS: xcode-select --install)"
else
  printf '#include <span>\n#include <concepts>\ntemplate <std::floating_point T> T twice(T x) { return 2 * x; }\nint main() { int a[2]{}; return int(std::span(a).size()) - 2 + int(twice(0.0)); }\n' >"$tmp/t.cpp"
  if "$cxx" -std=c++20 "$tmp/t.cpp" -o "$tmp/t" 2>"$tmp/err" && "$tmp/t"; then ok "C++20 compiler" "$cxx ($("$cxx" --version | head -n1))"
  else need "C++20 compiler" "$cxx cannot build C++20 (GCC 11+ or Clang 14+): $(head -n1 "$tmp/err")"; fi
fi
if has glslc; then ok glslc "$(glslc --version 2>/dev/null | head -n1)"
else need glslc "the shader compiler: $(hint shaderc glslc glslc shaderc)"; fi
if [ $os = linux ]; then
  if has pkg-config; then
    miss=""
    for m in wayland-client wayland-cursor wayland-egl xkbcommon x11 xrandr xinerama xcursor xi; do pkg-config --exists "$m" || miss="$miss $m"; done
    if has wayland-scanner; then :; else miss="$miss wayland-scanner"; fi
    if [ -z "$miss" ]; then ok "window libraries" "X11 and Wayland development files (GLFW is built from source)"
    else need "window libraries" "missing:$miss: $(hint 'wayland libxkbcommon libx11 libxrandr libxinerama libxcursor libxi wayland-protocols' 'libwayland-dev libxkbcommon-dev wayland-protocols libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev' 'wayland-devel libxkbcommon-devel wayland-protocols-devel libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel' '')"; fi
  else need pkg-config "$(hint pkgconf pkg-config pkgconf-pkg-config pkg-config)"; fi
fi

echo "Run"
loader=""
if [ $os = mac ]; then
  for f in "${VULKAN_SDK:+$VULKAN_SDK/lib/libvulkan.dylib}" /opt/homebrew/lib/libvulkan.dylib /usr/local/lib/libvulkan.dylib; do [ -n "$f" ] && [ -e "$f" ] && { loader=$f; break; }; done
else
  loader=$( { ldconfig -p 2>/dev/null || /sbin/ldconfig -p 2>/dev/null; } | awk '/libvulkan\.so\.1 / {print $NF; exit}')
  [ -n "$loader" ] || for f in /usr/lib/libvulkan.so.1 /usr/lib/x86_64-linux-gnu/libvulkan.so.1 /usr/lib64/libvulkan.so.1 /usr/lib/aarch64-linux-gnu/libvulkan.so.1; do [ -e "$f" ] && { loader=$f; break; }; done
fi
if [ -n "$loader" ]; then ok "Vulkan loader" "$loader"
else need "Vulkan loader" "$(hint vulkan-icd-loader libvulkan1 vulkan-loader 'vulkan-loader molten-vk')"; fi
if has vulkaninfo; then
  if vulkaninfo --summary >"$tmp/vi" 2>/dev/null; then
    best=$(awk -F'= ' '/apiVersion/ {gsub(/[^0-9.]/, "", $2); print $2}' "$tmp/vi" | sort -V | tail -n1)
    name=$(awk -F'= ' '/deviceName/ {print $2; exit}' "$tmp/vi")
    if [ -n "$best" ] && version_ge "$best" 1.3; then ok "Vulkan 1.3 device" "$name (Vulkan $best)"
    else want "Vulkan 1.3 device" "none found (best: ${best:-none}); update the driver, or install Mesa's lavapipe to run on the CPU: $(hint vulkan-swrast mesa-vulkan-drivers mesa-vulkan-drivers '')"; fi
    if grep -q VK_LAYER_KHRONOS_validation "$tmp/vi"; then ok "validation layers" "VK_LAYER_KHRONOS_validation (needed by --selftest)"
    else want "validation layers" "--selftest needs them: $(hint vulkan-validation-layers vulkan-validationlayers vulkan-validation-layers vulkan-validationlayers)"; fi
  else want "Vulkan 1.3 device" "vulkaninfo found no device: is a Vulkan driver installed?"; fi
else want vulkaninfo "not installed, so the GPU and the validation layers were not checked: $(hint vulkan-tools vulkan-tools vulkan-tools vulkan-tools)"; fi

echo "Data (tools/fetch_data.sh)"
for t in curl tar; do if has $t; then ok $t "$(command -v $t)"; else need $t "$(hint $t $t $t $t)"; fi; done
if has sha256sum || has shasum; then ok "sha256sum or shasum" "$(command -v sha256sum || command -v shasum)"; else need sha256sum "$(hint coreutils coreutils coreutils coreutils)"; fi

echo "Optional"
if has ffmpeg; then ok ffmpeg "--video works"; else want ffmpeg "--video needs it: $(hint ffmpeg ffmpeg ffmpeg ffmpeg)"; fi
if has uv; then ok uv "rebuilding the data from upstream (OHOP_FROM_SOURCE=1) works"; else printf '  -        %-24s %s\n' uv "only needed with OHOP_FROM_SOURCE=1 or when a release download fails (https://docs.astral.sh/uv/)"; fi
if has magick || has uv || has sips; then ok "image resizer" "$(command -v magick || command -v uv || command -v sips) (cuts the 16K and 43K Earth maps)"
else want "image resizer" "without uv or ImageMagick the 16K/43K Earth maps are skipped (the 8K ones are used): $(hint imagemagick imagemagick ImageMagick imagemagick)"; fi

echo
if [ $missing -gt 0 ]; then echo "check_deps: $missing required item(s) missing, $warned warning(s)"; exit 1; fi
echo "check_deps: everything required is installed ($warned warning(s))"
