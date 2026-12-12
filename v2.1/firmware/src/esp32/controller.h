#pragma once

namespace access_v2 {
void service(bool idle);
#ifdef D5_LEGACY_COMPAT
class LegacySession;
LegacySession& legacySession();
bool legacyAllowed();
bool legacyReady();
#endif
}
