#pragma once

namespace transport {
void requireSuccess(int result);
void measure(const char* event);
void rejected(const char* reason, int result);
}
