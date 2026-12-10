#include "radio_policy.h"
#include <cassert>
int main() {
  uint8_t frame[] = {0,0,3,0};
  for (int i=0; i<256; ++i) {
    frame[3]=i;
    assert(radio::readOperation(frame,4)==(i==1 || i==2));
    assert(!radio::readOperation(frame,3));
  }
  frame[2]=2; frame[3]=1;
  assert(!radio::readOperation(frame,4));
}
