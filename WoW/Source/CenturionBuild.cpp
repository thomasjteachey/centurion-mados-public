#include "WoW/Common/CenturionClient.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Storm/H/storm.h"

namespace {
struct RealmBuild {
    uint32_t number = 12342;
    char text[6] = "12342";

    // A realm with its own game data has its own build, so that the login server only lets a client in whose data
    // is that realm's. The number travels in the realm's data archive: CenturionBuild.txt, five digits.
    RealmBuild() {
        void* data = nullptr;
        uint32_t size = 0;
        if (!SFile::LoadFile("CenturionBuild.txt", &data, &size, 0, nullptr)) {
            return;
        }
        const char* digits = static_cast<const char*>(data);
        uint32_t value = 0;
        uint32_t count = 0;
        while (count < size && count < 5 && digits[count] >= '0' && digits[count] <= '9') {
            value = value * 10 + (digits[count] - '0');
            ++count;
        }
        if (count == 5 && value <= 0xFFFF) {
            this->number = value;
            for (uint32_t i = 0; i < 5; ++i) {
                this->text[i] = digits[i];
            }
        }
        SFile::Unload(data);
    }
};

const RealmBuild& GetRealmBuild() {
    static const RealmBuild build;
    return build;
}
}

uint32_t CenturionClient::Build() {
    return GetRealmBuild().number;
}

const char* CenturionClient::BuildText() {
    return GetRealmBuild().text;
}

bool CenturionClient::IsOurRealm(const char* realmName) {
    static const char* const realms[] = { "Centurion", "CenturionDev", "Eternity" };
    if (!realmName) {
        return false;
    }
    for (const char* realm : realms) {
        if (!SStrCmpUTF8I(realmName, realm, STORM_MAX_STR)) {
            return true;
        }
    }
    return false;
}
