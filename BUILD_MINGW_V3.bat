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
echo [OK] portable-mingw\YaMusic.exe
pause
exit /b 0
:fail
echo.
echo [ERROR] Build not completed. See build_mingw.log if present.
echo If MSYS2 closed during a core update, run this BAT again.
pause
exit /b 1
#===BASH-PAYLOAD===
set -Eeuo pipefail
export PATH=/ucrt64/bin:/usr/bin
cd "$(cygpath -u "$YM_ROOT")"
exec > >(tee build_mingw.log) 2>&1
trap 'echo "[ERROR] Failed at line $LINENO (exit $?). See build_mingw.log."' ERR
[[ "$MSYSTEM" == UCRT64 && -f CMakeLists.txt && -f Main.qml ]] || { echo '[ERROR] Wrong project or environment.'; exit 1; }
echo '=== YaMusic / GCC x64 UCRT64 / builder 3 / grouped runtime ==='
prefix=mingw-w64-ucrt-x86_64
packages=("$prefix-gcc" "$prefix-cmake" "$prefix-ninja" "$prefix-pkgconf" "$prefix-qt6-base" "$prefix-qt6-declarative" "$prefix-qt6-multimedia" "$prefix-qt6-svg" "$prefix-taglib" "$prefix-ffmpeg" "$prefix-python" "$prefix-portaudio-asio")
missing=()
for p in "${packages[@]}"; do pacman -Q "$p" >/dev/null 2>&1 || missing+=("$p"); done
if ((${#missing[@]})); then
  printf '[SETUP] Missing: %s\n' "${missing[@]}"
  echo 'MSYS2 requires a full update before installing packages.'
  echo 'This can download several GB and update your existing UCRT64 tools.'
  read -r -p 'Update and install? [y/N] ' answer
  [[ "$answer" =~ ^[Yy]$ ]] || exit 1
  pacman -Syu --noconfirm
  pacman -Syu --noconfirm
  pacman -S --needed --noconfirm "${packages[@]}"
fi
for tool in g++ cmake ninja pkg-config objdump windeployqt ffmpeg ffprobe python; do command -v "$tool"; done
qtpaths6 --qt-version || qtpaths --qt-version
g++ --version
# Validate source-only checks before expensive compilation. Do not remove user files.
echo '[CHECK] QML source checks (before CMake/Ninja)'
if [[ -e qml/Pages/AiControlPage.qml ]]; then
  echo '[ERROR] Obsolete file: qml/Pages/AiControlPage.qml (removed in 0.18.20).'
  echo 'Move it outside the source tree or extract the archive into an empty directory.'
  exit 1
fi
python tests/test_modern_buttons.py
python tests/test_icon_concept_a.py
python tests/test_player_surfaces.py
python tests/test_ui_audit.py
# MinGW compatibility fixes are now part of the source tree.
src="$PWD"
build="$src/build-mingw-ucrt64"
portable="$src/portable-mingw"
stage="$src/portable-mingw.staging"
# Do not inherit an incompatible Qt / compiler from Windows PATH.
unset Qt6_DIR QTDIR QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH CMAKE_PREFIX_PATH CC CXX CFLAGS CXXFLAGS LDFLAGS PKG_CONFIG_PATH PKG_CONFIG_LIBDIR CMAKE_TOOLCHAIN_FILE
export PKG_CONFIG_PATH=/ucrt64/lib/pkgconfig:/ucrt64/share/pkgconfig
qtroot=$(cygpath -m /ucrt64)
# Keep a separate build directory from Visual Studio and official presets.
fresh=()
if [[ -f "$build/CMakeCache.txt" && ! -f "$build/.yamusic-0171" ]]; then
  echo '[INFO] Resetting CMake cache for new Windows icon resources.'
  fresh=(--fresh)
fi
if [[ -f "$build/CMakeCache.txt" ]]; then
  cached_src=$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$build/CMakeCache.txt" | tr -d '\r')
  current_src=$(cygpath -m "$src")
  if [[ "${cached_src,,}" != "${current_src,,}" ]]; then
    echo '[INFO] Project moved. Resetting CMake cache.'
    fresh=(--fresh)
  fi
fi
cmake "${fresh[@]}" -S "$src" -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER="$qtroot/bin/g++.exe" \
  -DCMAKE_PREFIX_PATH="$qtroot" \
  -DPython3_EXECUTABLE="$qtroot/bin/python.exe" \
  -DBUILD_WITH_QT_DEPLOYMENT=OFF \
  -DYAMUSIC_PORTABLE_LAUNCHER=ON \
  -DYAMUSIC_NATIVE_AUDIO=ON
touch "$build/.yamusic-0171"
jobs=$(nproc)
((jobs <= 4)) || jobs=4
cmake --build "$build" --parallel "$jobs"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$build" --output-on-failure --timeout 120
[[ -f "$build/YaMusic.exe" && -f "$build/YaMusicLauncher.exe" ]]
# Build a new package without touching an existing successful package.
rm -rf -- "$stage"
mkdir -p "$stage"
cp "$build/YaMusic.exe" "$build/YaMusicNativeAudio.exe" "$stage/"
cp /ucrt64/share/doc/portaudio/LICENSE.txt "$stage/PortAudio-LICENSE.txt"
# Download tools: use the same FFmpeg build as Qt Multimedia.
cp /ucrt64/bin/ffmpeg.exe /ucrt64/bin/ffprobe.exe "$stage/"
windeployqt --release --no-translations --no-compiler-runtime --qmldir "$src/qml" "$stage/YaMusic.exe"
# Ensure media, TLS and image plugins are included. Qt may load these dynamically.
qtplugins=$(qtpaths6 --query QT_INSTALL_PLUGINS 2>/dev/null || qtpaths --query QT_INSTALL_PLUGINS)
qtplugins=$(cygpath -u "${qtplugins%$'\r'}")
[[ -d "$qtplugins" ]] || { echo '[ERROR] Qt plugin directory not found'; exit 1; }
for sub in multimedia tls imageformats; do
  plugin_src="$qtplugins/$sub"
  if [[ -d "$plugin_src" ]]; then
    mkdir -p "$stage/$sub"
    find "$plugin_src" -maxdepth 1 -type f -iname '*.dll' -exec cp -f {} "$stage/$sub/" \;
  fi
done
# Qt uses plugin folders alongside the exe and QML modules in qml/.
printf '[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\n' > "$stage/qt.conf"
# windeployqt does not reliably collect TagLib and all MinGW/FFmpeg DLLs.
# Resolve every normal PE import recursively from UCRT64, without copying OS DLLs.
declare -A checked=() available=() system=()
while IFS= read -r -d '' dll; do name=${dll##*/}; available[${name,,}]="$dll"; done < <(find /ucrt64/bin -maxdepth 1 -type f -iname '*.dll' -print0)
# Windows environment names are case-insensitive in CMD, but not in Bash.
# Pass the root explicitly and accept the common MSYS2 spellings as fallback.
winroot="${YM_WINROOT:-${SYSTEMROOT:-${SystemRoot:-${WINDIR:-${windir:-}}}}}"
if [[ -z "$winroot" ]]; then
  echo '[ERROR] Windows system root is not available in the environment.'; exit 1
fi
sysdir="$(cygpath -u "$winroot")/System32"
if [[ ! -d "$sysdir" ]]; then
  echo "[ERROR] Windows system DLL directory not found: $sysdir"; exit 1
fi
echo "[CHECK] Windows system DLL directory: $sysdir"
while IFS= read -r -d '' dll; do name=${dll##*/}; system[${name,,}]=1; done < <(find "$sysdir" -maxdepth 1 -type f -iname '*.dll' -print0)
mapfile -d '' -t queue < <(find "$stage" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print0)
for ((i=0;i<${#queue[@]};i++)); do
  file=${queue[i]}
  [[ -z ${checked[$file]+x} ]] || continue
  checked[$file]=1
  imports=$(objdump -p "$file" | awk '/DLL Name:/ {print $3}')
  while IFS= read -r dep; do
    dep=${dep%$'\r'}
    [[ -n "$dep" ]] || continue
    key=${dep,,}
    case "$key" in api-ms-*|ext-ms-*) continue;; esac
    [[ -z ${system[$key]+x} ]] || continue
    # Case-insensitive Windows file lookup covers an already deployed DLL.
    if [[ -f "$stage/$dep" || -f "${file%/*}/$dep" ]]; then continue; fi
    if [[ -z ${available[$key]+x} ]]; then
      echo "[ERROR] Missing runtime DLL: $dep (required by $file)"; exit 1
    fi
    cp "${available[$key]}" "$stage/$dep"
    queue+=("$stage/$dep")
  done <<< "$imports"
done
[[ -f "$stage/platforms/qwindows.dll" ]] || { echo '[ERROR] Missing Qt Windows platform plugin'; exit 1; }
[[ -f "$stage/multimedia/ffmpegmediaplugin.dll" ]] || { echo '[ERROR] Missing Qt FFmpeg multimedia plugin'; exit 1; }
[[ -d "$stage/qml/QtQuick" ]] || { echo '[ERROR] Missing QtQuick QML modules'; exit 1; }
"$stage/ffmpeg.exe" -version >/dev/null
"$stage/ffprobe.exe" -version >/dev/null
# The public launcher must not depend on Qt or MinGW DLLs.
launcher_imports=$(objdump -p "$build/YaMusicLauncher.exe" | awk '/DLL Name:/ {print $3}')
[[ -n "$launcher_imports" ]] || { echo '[ERROR] No launcher imports found'; exit 1; }
while IFS= read -r dep; do
  dep=${dep%$'\r'}; key=${dep,,}
  case "$key" in api-ms-*|ext-ms-*) continue;; esac
  [[ -n ${system[$key]+x} ]] || { echo "[ERROR] Launcher requires non-system DLL: $dep"; exit 1; }
done <<< "$launcher_imports"
bash "$src/scripts/organize_portable.sh" "$stage" "$build/YaMusicLauncher.exe"
cp LICENSE "$stage/LICENSE"
cp AUTHORS.md "$stage/AUTHORS.md"
# Final checks with the MSYS2 runtime removed from PATH. The Qt test runs
# without constructing the authenticated application controllers.
(
  unset QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH QT_QPA_PLATFORM
  export PATH="$sysdir"
  "$stage/runtime/bin/ffmpeg.exe" -version >/dev/null &&
  "$stage/runtime/bin/ffprobe.exe" -version >/dev/null &&
  "$stage/runtime/bin/YaMusicNativeAudio.exe" --selftest &&
  "$stage/YaMusic.exe" --deployment-check
) || {
  [[ ! -f "$stage/deployment-check.log" ]] || cat "$stage/deployment-check.log"
  echo '[ERROR] Grouped deployment smoke test failed; previous package preserved.'
  exit 1
}
[[ -f "$stage/deployment-check.log" ]] || { echo '[ERROR] No deployment check report'; exit 1; }
cat "$stage/deployment-check.log"
grep -q '^PASS:' "$stage/deployment-check.log"
rm -f -- "$stage/deployment-check.log"
# Preserve previous successful output until the new package is complete.
rm -rf -- "$portable.previous"
if [[ -d "$portable" ]]; then mv "$portable" "$portable.previous"; fi
if ! mv "$stage" "$portable"; then
  if [[ -d "$portable.previous" && ! -e "$portable" ]]; then mv "$portable.previous" "$portable"; fi
  exit 1
fi
echo '[OK] Build, CTest and runtime import checks completed.'
echo "[EXE] $(cygpath -w "$portable/YaMusic.exe")"
