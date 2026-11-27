#pragma once
#include "ByteBudget.h"
inline constexpr std::size_t audioStreamReservation = 257ULL*1024*1024;
inline ByteBudget &audioBufferBudget() {
  static ByteBudget budget(768ULL*1024*1024);
  return budget;
}
