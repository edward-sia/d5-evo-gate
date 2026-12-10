#include "legacy.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <openssl/sha.h>

using namespace access_v2;
bool access_v2::hashBytes(const uint8_t* bytes, size_t size, Id& result) {
  return SHA256(bytes, size, result.data()) != nullptr;
}
struct Relay : Output {
  bool available = true;
  int pulses = 0;
  bool ready() override { return available; }
  bool pulse() override { ++pulses; return true; }
};
static unsigned seed;
static void randomBytes(uint8_t* value, size_t n) {
  for (size_t i = 0; i < n; ++i) value[i] = uint8_t(seed++);
}
int main() {
  constexpr char phrase[] = "synthetic trial only";
  constexpr char proof[] = "AUTHRESP A05E07773014F001253EA92C73DF952C747499CA5E4B5FBD65FF3DE980CE57E0";
  Relay relay;
  LegacySession session(phrase, randomBytes, relay);
  auto command = [&](const char* text, uint32_t now, bool allowed = true) {
    return session.command(reinterpret_cast<const uint8_t*>(text), strlen(text), now, allowed);
  };
  assert(!LegacySession::configured("") && !LegacySession::configured("   "));
  assert(LegacySession::configured(phrase));
  assert(!command("PED", 0));
  session.open(0);
  assert(!strcmp(session.challenge(), "000102030405060708090A0B0C0D0E0F"));
  assert(!command("TRIGGER", 1));
  assert(!command("SETUP", 1));
  assert(command(proof, 2));
  assert(!strcmp(session.auth(3), "authorized"));
  assert(strcmp(session.challenge(), "000102030405060708090A0B0C0D0E0F"));
  assert(command("PED", 4));
  relay.available = false;
  assert(!command("TRIGGER", 5));
  relay.available = true;
  assert(command("TRIGGER", 5005));
  assert(!command("PED", 30002));
  assert(!command(proof, 30003));
  assert(!strcmp(session.auth(30004), "denied"));
  session.close();
  seed = 0;
  session.open(30005);
  assert(!command(proof, 30006));  // Lockout survives reconnect.
  assert(!command("PED", 30007));
  assert(command(proof, 45003));
  assert(!command("PED", 45004, false));
  assert(!command("PED", 45005)); // Turning back on cannot restore a session.
  session.close();
  seed = 0;
  session.open(50000);
  assert(session.prepare(0, (const uint8_t*)proof, 18));
  assert(!session.prepare(17, (const uint8_t*)proof, 18));
  assert(!session.execute(50001, true));
  assert(session.prepare(0, (const uint8_t*)proof, 18));
  session.cancelPrepared();
  assert(!session.execute(50001, true));
  for (size_t i = 0; i < strlen(proof); i += 18) {
    size_t n = strlen(proof)-i;
    assert(session.prepare(i, (const uint8_t*)proof+i, n < 18 ? n : 18));
  }
  assert(session.execute(50002, true));
  assert(!session.execute(50002, true));
  assert(!session.command((const uint8_t*)"PED\0x", 5, 50003, true));
  session.close();
  session.open(50005);
  assert(!command("PED", 50006));
  assert(relay.pulses == 2);
  seed = 0;
  session.open(UINT32_MAX-100);
  assert(command(proof, UINT32_MAX-90));
  assert(!strcmp(session.auth(20), "authorized"));
  assert(!command("PED", 30000));
  LegacySession blank("", randomBytes, relay);
  blank.open(1);
  assert(!blank.command((const uint8_t*)proof, strlen(proof), 2, true));
  assert(!blank.command((const uint8_t*)"PED", 3, 3, true));
  assert(relay.pulses == 2);
  puts("Legacy authentication, session isolation, lockout, long writes and shared output checks passed");
}

