#!/usr/bin/env bash
# Rearrange a complete, already audited windeployqt staging directory.
set -Eeuo pipefail
[[ $# == 2 ]] || { echo 'Usage: organize_portable.sh STAGE LAUNCHER' >&2; exit 2; }
stage=$1
launcher=$2
[[ -f "$launcher" && -f "$stage/YaMusic.exe" && -f "$stage/ffmpeg.exe" && -f "$stage/ffprobe.exe" && -f "$stage/platforms/qwindows.dll" && -f "$stage/multimedia/ffmpegmediaplugin.dll" && -d "$stage/qml/QtQuick" && ! -e "$stage/runtime" ]] || { echo '[ERROR] Incomplete flat deployment or already organized.' >&2; exit 1; }
mkdir -p "$stage/runtime/bin" "$stage/runtime/plugins"
mapfile -d '' -t entries < <(find "$stage" -mindepth 1 -maxdepth 1 -print0)
for item in "${entries[@]}"; do
  name=${item##*/}
  case "$name" in
    runtime) continue ;;
    qml) mv -- "$item" "$stage/runtime/qml" ;;
    LICENSE|AUTHORS.md) continue ;;
    *)
      if [[ -d "$item" ]]; then mv -- "$item" "$stage/runtime/plugins/";
      elif [[ -f "$item" ]]; then mv -- "$item" "$stage/runtime/bin/";
      else echo "[ERROR] Unexpected staging entry: $item" >&2; exit 1; fi ;;
  esac
done
printf '[Paths]\nPrefix=..\nBinaries=bin\nLibraries=bin\nPlugins=plugins\nQmlImports=qml\n' > "$stage/runtime/bin/qt.conf"
printf 'YaMusic portable layout v1\n' > "$stage/runtime/bin/.yamusic-layout"
cp -- "$launcher" "$stage/YaMusic.exe"
[[ -f "$stage/runtime/bin/YaMusic.exe" && -f "$stage/runtime/plugins/platforms/qwindows.dll" && -f "$stage/runtime/plugins/multimedia/ffmpegmediaplugin.dll" && -d "$stage/runtime/qml/QtQuick" ]]
