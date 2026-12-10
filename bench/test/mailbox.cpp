#include "../src/mailbox.h"
#include <cassert>

int main() {
  Mailbox box;
  uint8_t payload[244];
  const uint8_t small[] = {0, 0, 20};
  const uint8_t large[] = {0, 0, 244};
  const uint8_t shortLimit[] = {0, 0, 19};
  const uint8_t oversized[] = {0, 0, 245};
  uint8_t data[245] = {0, 1, 42};

  assert(!box.submit(data, 3));
  assert(!box.submit(shortLimit, 3));
  assert(!box.submit(oversized, 3));
  assert(!box.submit(small, 2));
  assert(box.submit(small, 3));
  assert(!box.submit(large, 3));
  assert(!box.pending.take(payload, sizeof(payload)));
  assert(!box.submit(data, 2));
  assert(!box.submit(data, 21));
  assert(box.submit(data, 20));
  assert(!box.submit(data, 20));
  data[1] = 3;
  assert(!box.submit(data, 20));
  data[1] = 2;
  assert(box.submit(data, 3));
  assert(box.pending.take(payload, sizeof(payload)) == 19 && payload[0] == 42 && payload[18] == 42);
  assert(!box.pending.take(payload, sizeof(payload)));

  box.reset();
  assert(box.submit(large, 3));
  data[1] = 1;
  assert(!box.submit(data, sizeof(data)));
  assert(box.submit(data, 244));
  assert(box.pending.take(payload, sizeof(payload)) == 242);

  // While the loop checks certificates, small frames can arrive back-to-back.
  box.reset();
  assert(box.submit(small, 3));
  for (unsigned i = 1; i <= 227; ++i) {
    data[1] = data[2] = i;
    assert(box.submit(data, 20));
  }
  assert(box.peak == 4086);
  data[1] = 228;
  assert(!box.submit(data, 20));  // 4086 bytes queued, only 10 bytes free.
  for (unsigned i = 1; i <= 227; ++i) {
    assert(box.pending.take(payload, 18) == 18);
    assert(payload[0] == i);
  }
  assert(box.submit(data, 20));
  box.reset();
  assert(!box.pending.used && !box.peak && !box.limit && box.expected == 1);
}
