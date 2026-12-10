// Exercise the same TLS state machine as the board over pipes on the Mac.
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "../src/tls_session.h"

namespace bench {
void requireSuccess(int result) {
  if (result != 0) {
    fprintf(stderr, "Initialization failed (%d)\n", result);
    exit(1);
  }
}
void measure(const char* event) { fprintf(stderr, "%s\n", event); }
void rejected(const char* reason, int result) { fprintf(stderr, "%s (%d)\n", reason, result); }
}

int main() {
  using namespace bench;
  configureTLS();
  requireSuccess(beginSession());
  Mailbox box;
  const uint8_t setup[] = {0, 0, 20};
  if (!box.submit(setup, sizeof(setup))) return 1;
  while (true) {
    uint8_t request[20] = {uint8_t(box.expected >> 8), uint8_t(box.expected)};
    ssize_t size = read(STDIN_FILENO, request + 2, 18);
    if (size <= 0) break;
    if (!box.submit(request, size + 2)) return 1;
    uint8_t input[18];
    size_t received = box.pending.take(input, sizeof(input));
    if (!advanceTLS(input, received)) return 1;
    while (outgoing.used) {
      uint8_t payload[18];
      size_t count = outgoing.take(payload, sizeof(payload));
      if (write(STDOUT_FILENO, payload, count) != ssize_t(count)) return 1;
    }
  }
  resetSession();
}
