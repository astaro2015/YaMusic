#pragma once
#include <string_view>
#include <charconv>
#include <cstdint>
#include <algorithm>
namespace DecodeValidation {
// FFmpeg hash muxer emits SHA256=<digest> for actual decoded PCM bytes.
// A successful process with zero decoded bytes hashes the empty string.
[[nodiscard]] constexpr bool nonEmptyPcmHash(std::string_view value) noexcept {
    constexpr std::string_view prefix = "SHA256=";
    if (!value.starts_with(prefix) || value.size() != prefix.size() + 64) return false;
    const auto hash = value.substr(prefix.size());
    for (char c : hash) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return hash != "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
}
// FFmpeg writes one hash followed by machine-readable progress records.
// A positive, bounded output timestamp and completion marker are mandatory.
[[nodiscard]] inline bool complete(std::string_view output, std::int64_t expectedMs) noexcept {
    bool hashOk=false, finished=false;
    std::int64_t micros=-1;
    while (!output.empty()) {
        const auto n=output.find('\n');
        auto line=output.substr(0,n);
        if (n==std::string_view::npos) output={}; else output.remove_prefix(n+1);
        if (!line.empty() && line.back()=='\r') line.remove_suffix(1);
        if (line.starts_with("SHA256=")) {
            if (hashOk || !nonEmptyPcmHash(line)) return false;
            hashOk=true;
        } else if (line.starts_with("out_time_us=")) {
            const auto v=line.substr(12); std::int64_t parsed=0;
            const auto result=std::from_chars(v.data(),v.data()+v.size(),parsed);
            micros=result.ec==std::errc{} && result.ptr==v.data()+v.size()?parsed:-1;
        } else if (line=="progress=end") finished=true;
    }
    if (!hashOk || !finished || micros<=0 || micros>86400000000LL) return false;
    if (expectedMs<=0) return true;
    const auto decodedMs=micros/1000;
    const auto tolerance=std::max<std::int64_t>(2000,expectedMs/20);
    // Compare using nonnegative operands to avoid signed overflow.
    return (decodedMs>=expectedMs?decodedMs-expectedMs:expectedMs-decodedMs)<=tolerance;
}
}
