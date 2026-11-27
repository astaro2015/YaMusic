@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0"
set "YM_ROOT=%CD%"
set "YM_SELF=%~f0"
set "YM_WINROOT=%SystemRoot%"
if not defined YM_WINROOT set "YM_WINROOT=%WINDIR%"
if not exist "CMakeLists.txt" (
  echo [ERROR] Put this BAT beside CMakeLists.txt in YaMusic-main.
  goto fail
)
if not defined MSYS2_ROOT set "MSYS2_ROOT=C:\msys64"
if not exist "%MSYS2_ROOT%\usr\bin\bash.exe" if exist "D:\msys64\usr\bin\bash.exe" set "MSYS2_ROOT=D:\msys64"
if not exist "%MSYS2_ROOT%\usr\bin\bash.exe" (
  echo [SETUP] MSYS2 not found. Enter its installation folder.
  echo Official installer: https://www.msys2.org/
  set /p "MSYS2_ROOT=MSYS2 folder: "
)
if not exist "%MSYS2_ROOT%\usr\bin\bash.exe" (
  echo [ERROR] MSYS2 bash.exe not found. Install MSYS2 first.
  goto fail
)
set "MSYSTEM=UCRT64"
set "CHERE_INVOKING=1"
set "MSYS2_PATH_TYPE=minimal"
set "BASH_ENV="
set "ENV="
set "YM_PAYLOAD=%TEMP%\yamusic_build_%RANDOM%_%RANDOM%.sh"
powershell.exe -NoLogo -NoProfile -NonInteractive -Command "$s=[IO.File]::ReadAllText($env:YM_SELF); $m='#===BASH-'+'PAYLOAD==='; $i=$s.IndexOf($m); if($i -lt 0){exit 1}; $t=$s.Substring($i+$m.Length).TrimStart([char]13,[char]10).Replace([string][char]13,''); [IO.File]::WriteAllText($env:YM_PAYLOAD,$t,[Text.Encoding]::ASCII)"
if errorlevel 1 goto fail
"%MSYS2_ROOT%\usr\bin\bash.exe" -lc "bash \"$(cygpath -u \"$YM_PAYLOAD\")\""
set "YM_RC=%ERRORLEVEL%"
del /q "%YM_PAYLOAD%" >nul 2>nul
if not "%YM_RC%"=="0" goto fail
echo.
echo [OK] YaMusic-static.exe
pause
exit /b 0
:fail
echo.
echo [ERROR] Build not completed. See build_static.log if present.
echo If MSYS2 closed during a core update, run this BAT again.
pause
exit /b 1
#===BASH-PAYLOAD===
set -Eeuo pipefail
export PATH=/ucrt64/bin:/usr/bin
cd "$(cygpath -u "$YM_ROOT")"
root="$PWD"
exec > >(tee "$root/build_static.log") 2>&1
trap 'echo "[ERROR] Failed at line $LINENO (exit $?). See build_static.log."' ERR
[[ "$MSYSTEM" == UCRT64 && -f CMakeLists.txt && -f Main.qml ]] || { echo '[ERROR] Wrong project or environment.'; exit 1; }
echo '=== YaMusic 0.16 / TRUE STATIC EXE / GCC UCRT64 ==='
prefix=mingw-w64-ucrt-x86_64
names=(gcc cmake ninja pkgconf qt6-static taglib zlib openssl freetype harfbuzz graphite2 glib2 gettext libiconv brotli bzip2 libjpeg-turbo libpng libtiff libwebp pcre2 zstd vulkan-headers vulkan-loader dbus)
packages=(); missing=()
for n in "${names[@]}"; do
  p="$prefix-$n"; packages+=("$p")
  pacman -Q "$p" >/dev/null 2>&1 || missing+=("$p")
done
if ((${#missing[@]})); then
  printf '[SETUP] Missing: %s\n' "${missing[@]}"
  echo '[SETUP] Static Qt alone is about 626 MB download / 3.15 GB installed.'
  read -r -p 'Update MSYS2 and install static dependencies? [y/N] ' answer
  [[ "$answer" =~ ^[Yy]$ ]] || exit 1
  pacman -Syu --noconfirm
  pacman -Syu --noconfirm
  pacman -S --needed --noconfirm "${packages[@]}"
fi
for tool in g++ cmake ninja objdump; do command -v "$tool"; done
qt=/ucrt64/qt6-static
for f in "$qt/lib/libQt6Core.a" "$qt/lib/libQt6Multimedia.a" "$qt/share/qt6/plugins/multimedia/libwindowsmediaplugin.a" /ucrt64/lib/libtag.a /ucrt64/lib/libz.a; do
  [[ -f "$f" ]] || { echo "[ERROR] Required static library not found: $f"; exit 1; }
done
# Keep the already working dynamic source and build intact.
src="$root/.yamusic-static-source"
build="$root/build-mingw-static"
mkdir -p "$src"
for f in CMakeLists.txt Main.qml main.cpp LICENSE cmake data qml resources src tests packaging scripts; do
  if [[ -e "$root/$f" ]]; then cp -au "$root/$f" "$src/"; fi
done
cd "$src"
# The source has a MinGW stub, but SDK detection can otherwise enable WinRT.
# Limit the original CMake condition to the supported compiler.
if grep -Fxq 'if(WIN32 AND CPPWINRT_INCLUDE_DIR)' CMakeLists.txt; then
  [[ -f CMakeLists.txt.before-mingw ]] || cp CMakeLists.txt CMakeLists.txt.before-mingw
  sed -i 's/^if(WIN32 AND CPPWINRT_INCLUDE_DIR)$/if(WIN32 AND NOT MINGW AND CPPWINRT_INCLUDE_DIR)/' CMakeLists.txt
  echo '[PATCH] Disabled MSVC-only SMTC implementation for MinGW.'
fi
# Windows SEH reported every exception as a generic failure. Preserve the
# original reason for other exceptions and classify access violations as SIGSEGV.
crash=src/Crash/CrashHandler.cpp
if grep -Fq 'SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *) -> LONG {' "$crash"; then
  [[ -f "$crash.before-mingw" ]] || cp "$crash" "$crash.before-mingw"
  sed -e '/SetUnhandledExceptionFilter(\[\](EXCEPTION_POINTERS \*) -> LONG {/ {
    s/EXCEPTION_POINTERS \*/EXCEPTION_POINTERS *exception/
    n
    s/persistReport(QStringLiteral(/persistReport((exception \&\& exception->ExceptionRecord \&\& exception->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) ? signalName(SIGSEGV) : QStringLiteral(/
  }' "$crash" > "$crash.mingw.tmp"
  if ! grep -Fq 'ExceptionCode == EXCEPTION_ACCESS_VIOLATION) ? signalName(SIGSEGV)' "$crash.mingw.tmp"; then
    rm -f "$crash.mingw.tmp"
    echo '[ERROR] Crash handler patch did not match; original left intact.'; exit 1
  fi
  mv "$crash.mingw.tmp" "$crash"
  echo '[PATCH] Windows access violations now report SIGSEGV.'
fi

# Override only the private source copy's TagLib finder. Never select libtag.dll.a.
cat > cmake/FindTagLib.cmake.static-tmp <<'CMAKE'
if(NOT EXISTS "${YAMUSIC_STATIC_TAGLIB}" OR NOT EXISTS "${YAMUSIC_STATIC_ZLIB}")
  message(FATAL_ERROR "Static TagLib or zlib archive missing")
endif()
add_library(TagLib::TagLib STATIC IMPORTED)
set_target_properties(TagLib::TagLib PROPERTIES
  IMPORTED_LOCATION "${YAMUSIC_STATIC_TAGLIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${YAMUSIC_STATIC_INCLUDE}"
  INTERFACE_COMPILE_DEFINITIONS TAGLIB_STATIC
  INTERFACE_LINK_LIBRARIES "${YAMUSIC_STATIC_ZLIB}")
set(TagLib_FOUND TRUE)
CMAKE
if ! cmp -s cmake/FindTagLib.cmake.static-tmp cmake/FindTagLib.cmake; then
  mv -f cmake/FindTagLib.cmake.static-tmp cmake/FindTagLib.cmake
else
  rm cmake/FindTagLib.cmake.static-tmp
fi
unset Qt6_DIR QTDIR QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH CMAKE_PREFIX_PATH CC CXX CFLAGS CXXFLAGS LDFLAGS PKG_CONFIG_PATH PKG_CONFIG_LIBDIR CMAKE_TOOLCHAIN_FILE
export PATH="$qt/bin:/ucrt64/bin:/usr/bin"
export PKG_CONFIG_PATH=/ucrt64/lib/pkgconfig:/ucrt64/share/pkgconfig
export PKG_CONFIG_ARGN=--static
qtw=$(cygpath -m "$qt")
uw=$(cygpath -m /ucrt64)
# The MSYS2 static Qt recipe uses the same suffix override and static linker flags.
cmake -S "$src" -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER="$uw/bin/g++.exe" \
  -DCMAKE_PREFIX_PATH="$qtw;$uw" \
  -DQt6_DIR="$qtw/lib/cmake/Qt6" \
  -DCMAKE_FIND_LIBRARY_SUFFIXES_OVERRIDE=.a \
  -DOPENSSL_USE_STATIC_LIBS=ON -DZLIB_USE_STATIC_LIBS=ON \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_WITH_QT_DEPLOYMENT=OFF \
  -DCMAKE_CXX_FLAGS=-Wa,-mbig-obj \
  '-DCMAKE_EXE_LINKER_FLAGS=-static -static-libgcc -static-libstdc++' \
  -DYAMUSIC_STATIC_TAGLIB="$uw/lib/libtag.a" \
  -DYAMUSIC_STATIC_ZLIB="$uw/lib/libz.a" \
  -DYAMUSIC_STATIC_INCLUDE="$uw/include"
jobs=$(nproc)
((jobs <= 4)) || jobs=4
cmake --build "$build" --parallel "$jobs"
ctest --test-dir "$build" --output-on-failure --timeout 120
exe="$build/YaMusic.exe"
[[ -f "$exe" ]]
# Audit the final PE, rejecting any MSYS2/Qt runtime DLL, even if installed locally.
winroot="${YM_WINROOT:-${SYSTEMROOT:-${SystemRoot:-${WINDIR:-${windir:-}}}}}"
[[ -n "$winroot" ]] || { echo '[ERROR] Windows root unavailable'; exit 1; }
sysdir="$(cygpath -u "$winroot")/System32"
[[ -d "$sysdir" ]]
imports=$(objdump -p "$exe" | awk '/DLL Name:/ {print $3}')
[[ -n "$imports" ]] || { echo '[ERROR] PE import audit returned no results'; exit 1; }
printf '%s\n' "$imports" > "$root/static_imports.txt"
bad=0
while IFS= read -r dep; do
  dep=${dep%$'\r'}; [[ -n "$dep" ]] || continue
  key=${dep,,}
  case "$key" in api-ms-*|ext-ms-*) continue;; esac
  if [[ -f "/ucrt64/bin/$dep" || -f "$qt/bin/$dep" || ! -f "$sysdir/$dep" ]]; then
    echo "[ERROR] Non-system DLL or unresolved import: $dep"; bad=1
  fi
done <<< "$imports"
((bad == 0)) || exit 1
# Publish only after compilation, tests and PE audit. No windeployqt, no unpacker.
cp -f "$exe" "$root/YaMusic-static.exe.tmp"
mv -f "$root/YaMusic-static.exe.tmp" "$root/YaMusic-static.exe"
echo '[OK] Static PE import audit and all tests passed.'
echo '[NOTE] Media backend: Windows Media Foundation; verify playback and HTTPS on Windows.'
echo "[EXE] $(cygpath -w "$root/YaMusic-static.exe")"
