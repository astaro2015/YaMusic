#pragma once
namespace Mp3FallbackPolicy {
// 400/404 can represent unsupported quality; never retry auth, quota or server failures.
constexpr bool canRetry(int http, int net, bool json) {
  return http == 400 || http == 404 || (http == 200 && net == 0 && json);
}
constexpr bool canRequestMp3(bool enabled, bool compatible, int http, int net, bool json) {
  return enabled && compatible && canRetry(http, net, json);
}
}
