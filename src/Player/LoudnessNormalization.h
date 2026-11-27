#pragma once
#include <algorithm>
#include <cmath>
namespace Playback {
// Distinguish missing/invalid metadata from a valid unity-gain decision.
enum class NormalizationSource { Missing, Invalid, R128, Legacy };
struct NormalizationInfo {
  NormalizationSource source = NormalizationSource::Missing;
  double gain = 1.0;
  double level = 0.0; // R128 integrated LUFS or legacy gain dB
  double peak = 0.0;  // R128 dBTP or legacy integer sample peak
  bool valid() const {
    return source == NormalizationSource::R128 || source == NormalizationSource::Legacy;
  }
};
inline bool validR128(double integrated, double truePeak) {
  return std::isfinite(integrated) && std::isfinite(truePeak) &&
      integrated >= -70.0 && integrated <= 5.0 && truePeak >= -100.0 && truePeak <= 12.0;
}
inline bool validLegacy(double gainDb, double samplePeak) {
  return std::isfinite(gainDb) && std::isfinite(samplePeak) &&
      gainDb >= -70.0 && gainDb <= 30.0 && samplePeak > 0.0 && samplePeak <= 32768.0;
}
// No amplification or dynamics processing. True peak margin is 1 dB.
inline double normalizationGain(double integrated, double truePeak) {
  if (!validR128(integrated, truePeak))
    return 1.0;
  const double db = std::min({0.0, -14.0 - integrated, -1.0 - truePeak});
  return std::pow(10.0, db / 20.0);
}
inline double legacyNormalizationGain(double gainDb, double samplePeak) {
  if (!validLegacy(gainDb, samplePeak))
    return 1.0;
  const double peakDb = 20.0 * std::log10(samplePeak / 32768.0);
  return std::pow(10.0, std::min({0.0, gainDb, -2.0 - peakDb}) / 20.0);
}
inline NormalizationInfo r128Info(double integrated, double truePeak) {
  if (!validR128(integrated, truePeak)) return {NormalizationSource::Invalid};
  return {NormalizationSource::R128, normalizationGain(integrated, truePeak), integrated, truePeak};
}
inline NormalizationInfo legacyInfo(double gainDb, double samplePeak) {
  if (!validLegacy(gainDb, samplePeak)) return {NormalizationSource::Invalid};
  return {NormalizationSource::Legacy, legacyNormalizationGain(gainDb, samplePeak), gainDb, samplePeak};
}
inline double gainDb(double gain) { return 20.0 * std::log10(gain); }
inline bool outputMatches(double expected, double actual) {
  return std::isfinite(expected) && std::isfinite(actual) && std::abs(expected - actual) <= std::max(1e-10, std::abs(expected) * 1e-5);
}
}
