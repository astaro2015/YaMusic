#pragma once
#include <cstdint>
#include <cstddef>
#include <string_view>
#include <optional>

// Validate the declared audio sample entry, not a byte-string found in mdat.
namespace LosslessFormat {
using View = std::string_view;
using std::size_t;
[[nodiscard]] inline std::optional<uint64_t> be(View v, size_t p, size_t n) {
  if(n>8 || p>v.size() || n>v.size()-p) return std::nullopt;
  uint64_t x = 0;
  for (size_t i = 0; i < n; ++i) x = (x << 8) | static_cast<unsigned char>(v[p+i]);
  return x;
}
struct Box { View type, payload; };
inline bool next(View &v, Box &b) {
  if (v.size() < 8) return false;
  uint64_t n = be(v, 0, 4).value(); size_t h = 8;
  if (n == 1) { if (v.size() < 16) return false; n = be(v, 8, 8).value(); h = 16; }
  else if (n == 0) n = v.size();
  if (n < h || n > v.size()) return false;
  b = {v.substr(4,4), v.substr(h,static_cast<size_t>(n)-h)};
  v.remove_prefix(static_cast<size_t>(n)); return true;
}
inline View child(View v, View type) {
  Box b;
  while (next(v,b)) if (b.type == type) return b.payload;
  return {};
}
inline bool mp4(View v) {
  View moov; bool media = false; Box top;
  while (!v.empty()) {
    if (!next(v,top)) return false;
    if (top.type == "moov") { if (!moov.empty()) return false; moov = top.payload; }
    if (top.type == "mdat" && !top.payload.empty()) media = true;
  }
  if (moov.empty() || !media) return false;
  View tracks = moov; Box trak; bool found = false;
  while (!tracks.empty()) {
    if (!next(tracks,trak)) return false;
    if (trak.type != "trak") continue;
    auto mdia = child(trak.payload,"mdia");
    auto hdlr = child(mdia,"hdlr");
    if (hdlr.size() < 12 || hdlr.substr(8,4) != "soun") continue;
    auto stsd = child(child(child(mdia,"minf"),"stbl"),"stsd");
    if (stsd.size() < 8) return false;
    const auto count = be(stsd,4,4).value(); stsd.remove_prefix(8);
    if (!count) return false;
    for (uint64_t i=0;i<count;++i) {
      Box entry;
      if (!next(stsd,entry) || entry.type != "fLaC" || entry.payload.size() < 28) return false;
      // FLAC sample description includes a mandatory dfLa configuration box.
      if (child(entry.payload.substr(28),"dfLa").size() < 4) return false;
      found = true;
    }
  }
  return found;
}
inline bool raw(View v) { return v.size() >= 4 && v.substr(0,4)=="fLaC"; }
}
