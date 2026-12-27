#ifndef WOW_COMMON_CENTURIONCLIENT_H
#define WOW_COMMON_CENTURIONCLIENT_H

#include <cstdint>

namespace CenturionClient {
// 12342, or the build that the loaded realm data asks for (see CenturionBuild.cpp).
uint32_t Build();
constexpr uint32_t EternityBuild = 12343;
const char* BuildText();
// The realms that run our server: full names, the character screen's requests, 20 characters.
bool IsOurRealm(const char* realmName);
constexpr uint8_t CharacterLimit = 20;
constexpr uint32_t GlueRequestOpcode = 0x002;
}

#endif
