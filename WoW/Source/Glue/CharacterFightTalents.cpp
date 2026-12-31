#include "WoW/Source/Glue/CharacterFightTalents.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include "Engine/Source/Base/CDataStore.h"
#include "WoW/Common/CenturionClient.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/WGUID.h"
#include "WoW/Source/WowServices/RealmConnection.h"
#include "WoW/Source/WowServices/WDataStore.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace {

constexpr const char* FILE_NAME = "WTF\\CharacterFight.talents";
constexpr uint32_t MOST_CHARACTERS = 64;
constexpr uint32_t MOST_TALENTS = 100;

std::map<uint64_t, std::vector<int32_t>> s_talents;
bool s_read;

// One line for each: the character, then its talents.
void Read() {
    s_read = true;
    FILE* file = std::fopen(FILE_NAME, "r");

    if (!file) {
        return;
    }

    char line[1200];

    while (s_talents.size() < MOST_CHARACTERS && std::fgets(line, sizeof(line), file)) {
        char* at = line;
        const uint64_t guid = std::strtoull(at, &at, 16);
        std::vector<int32_t> talents;

        while (guid && talents.size() < MOST_TALENTS) {
            const int32_t spell = std::strtol(at, &at, 10);

            if (spell <= 0) {
                break;
            }

            talents.push_back(spell);
        }

        if (!talents.empty()) {
            s_talents[guid] = talents;
        }
    }

    std::fclose(file);
}

void Write() {
    if (FILE* file = std::fopen(FILE_NAME, "w")) {
        for (const auto& [guid, talents] : s_talents) {
            std::fprintf(file, "%llX", static_cast<unsigned long long>(guid));

            for (const int32_t spell : talents) {
                std::fprintf(file, " %d", spell);
            }

            std::fputc('\n', file);
        }

        std::fclose(file);
    }
}

int32_t OnAnswer(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg) {
    char what[16] = {};
    uint32_t characters = 0;
    msg->GetString(what, sizeof(what));
    msg->Get(characters);

    if (std::strcmp(what, "TALENTS") || characters > MOST_CHARACTERS) {
        return 1;
    }

    std::map<uint64_t, std::vector<int32_t>> all;

    for (uint32_t i = 0; i < characters; i++) {
        uint64_t guid = 0;
        uint32_t count = 0;
        msg->Get(guid);
        msg->Get(count);

        if (!guid || count > MOST_TALENTS) {
            return 1;
        }

        std::vector<int32_t>& talents = all[guid];

        for (uint32_t k = 0; k < count; k++) {
            int32_t spell = 0;
            msg->Get(spell);

            if (spell > 0) {
                talents.push_back(spell);
            }
        }
    }

    s_read = true;

    if (all != s_talents) {
        s_talents = all;
        Write();
    }

    return 1;
}

}

void CharacterFightTalents::Ask() {
    const auto* connection = ClientServices::s_currentConnection;
    const auto* realm = ClientServices::GetSelectedRealm();

    if (!connection || !connection->m_connected || !connection->m_authenticated || connection->m_netState != NS_CONNECTED
            || !realm || !CenturionClient::IsOurRealm(realm->m_realmName)) {
        return;
    }

    ClientServices::SetMessageHandler(SMSG_DBLOOKUP, OnAnswer, nullptr);
    WDataStore msg;
    msg.Put(CenturionClient::GlueRequestOpcode);
    msg.PutString("TALENTS\t");
    msg.Finalize();
    ClientServices::Send2(&msg);
}

const std::vector<int32_t>& CharacterFightTalents::Of(const WOWGUID& guid) {
    static const std::vector<int32_t> none;

    if (!s_read) {
        Read();
    }

    const auto found = s_talents.find(guid.m_guid);
    return found != s_talents.end() ? found->second : none;
}
