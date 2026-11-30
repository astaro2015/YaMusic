#pragma once
#include <cmath>
#include <string_view>
namespace NativeAudio::Protocol {
[[nodiscard]] inline bool bitPerfectCandidate(bool running,bool exactFormat,bool progressed,bool underrun) noexcept {
    return running && exactFormat && progressed && !underrun;
}
[[nodiscard]] inline bool nativeVolumeAllowed(bool hardware,float volume,bool muted) noexcept {
    return !muted && std::isfinite(volume) && volume>=0 && volume<=1 && (hardware || volume==1.0f);
}
[[nodiscard]] inline bool integer(double n, double lo, double hi) noexcept {
    return std::isfinite(n) && n >= lo && n <= hi && std::floor(n) == n;
}
[[nodiscard]] inline bool started(double rate, double channels, double bits,
                                  std::string_view format, std::string_view mode) noexcept {
    return integer(rate, 8000, 384000) && integer(channels, 1, 8) &&
           (format == "float" ? bits == 32 : format == "integer" && (bits == 16 || bits == 24 || bits == 32)) &&
           (mode == "ASIO" || mode == "WASAPI Exclusive");
}
[[nodiscard]] inline bool requestedPrecision(double container, double valid, std::string_view format, std::string_view mode) noexcept {
    if(format=="float")return container==32 && valid==32;
    if(format!="integer")return false;
    return ((container==16||container==24||container==32)&&valid==container) ||
           (container==32&&valid==24&&mode=="WASAPI Exclusive");
}
[[nodiscard]] inline bool reportedWasapiFormat(double queryResult, double rate, double channels,
    double container, double valid, double tag, double requestedRate, double requestedChannels,
    double requestedValid, std::string_view format) noexcept {
    return integer(queryResult,16,64) && integer(rate,8000,384000) && integer(channels,1,8) &&
        rate==requestedRate && channels==requestedChannels && (container==16||container==24||container==32) &&
        integer(valid,1,container) && valid>=requestedValid &&
        ((format=="integer" && tag==1) || (format=="float" && tag==3 && container==32 && valid==32));
}
[[nodiscard]] inline bool buffering(double latencyMs, double capacity, double initial) noexcept {
    return (latencyMs==-1 || (std::isfinite(latencyMs) && latencyMs>=0 && latencyMs<=60000)) &&
           integer(capacity,1,1048576) && integer(initial,1,capacity);
}
[[nodiscard]] inline bool counter(double n) noexcept { return integer(n, 0, 9007199254740991.0); }
[[nodiscard]] inline bool position(double ms, double underrun, double hostEvents) noexcept {
    return integer(ms, 0, 86400000) && counter(underrun) && counter(hostEvents);
}
}
