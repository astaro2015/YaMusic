#pragma once
namespace Playback {
// Inspect each candidate at most once, even with repeat-all enabled.
// A rejected candidate is reported exactly once per scan.
template<class Accept, class Reject>
int findAllowed(int count, int start, int direction, bool wrap,
                Accept accept, Reject reject) {
  if (count <= 0 || (direction != 1 && direction != -1)) return -1;
  int i = start;
  for (int visited = 0; visited < count; ++visited, i += direction) {
    if (i < 0 || i >= count) {
      if (!wrap) return -1;
      i = i < 0 ? count - 1 : 0;
    }
    if (accept(i)) return i;
    reject(i);
  }
  return -1;
}
}
