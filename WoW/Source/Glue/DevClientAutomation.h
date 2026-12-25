#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "WoW/Source/Glue/CGlueMgr.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/WowServices/Types.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace DevClientAutomation {
    // CenturionDev unless MADOS_DEV_BENCHMARK_REALM names another test realm on this list.
    inline constexpr const char* kRealms[] = {"CenturionDev", "Eternity"};
    inline const char* Realm() {
        const char* wanted = std::getenv("MADOS_DEV_BENCHMARK_REALM");
        for (const char* realm : kRealms) {
            if (wanted && !std::strcmp(wanted, realm)) return realm;
        }
        return kRealms[0];
    }
    // Madosprobe (orc warrior) unless MADOS_DEV_BENCHMARK_CHARACTER names another one on this list.
    struct TestCharacter {
        const char* name;
        const char* fullName;
        const char* surnameRequest;
        uint8_t classID;
    };
    inline constexpr TestCharacter kCharacters[] = {
        {"Madosprobe", "Madosprobe Benchmark", "CenturionGlueRequest('SURNAME\\tMadosprobe\\tBenchmark')", 1},
        {"Madoshunt", "Madoshunt Benchmark", "CenturionGlueRequest('SURNAME\\tMadoshunt\\tBenchmark')", 3},
    };
    inline const TestCharacter& Character() {
        const char* wanted = std::getenv("MADOS_DEV_BENCHMARK_CHARACTER");
        for (const TestCharacter& character : kCharacters) {
            if (wanted && !std::strcmp(wanted, character.name)) return character;
        }
        return kCharacters[0];
    }
    inline bool s_loginRequested = false;
    inline bool s_loginStarted = false;
    inline bool s_characterRequested = false;
    inline bool s_worldRequested = false;

    inline void Report(const char* stage) {
        if (FILE* log = std::fopen("Logs/DevClientAutomation.log", "a")) {
            std::fprintf(log, "%s\n", stage);
            std::fclose(log);
        }
    }

    inline void StartLogin() {
        if (s_loginRequested) return;
        s_loginRequested = true;
        const char* account = std::getenv("MADOS_DEV_BENCHMARK_ACCOUNT");
        if (!account || std::strncmp(account, "MADOSQA", 7) || std::strlen(account) > 16) return;

        const CVar* realm = CVar::Lookup("realmName");
        if (!realm || std::strcmp(realm->m_stringValue.m_str, Realm())) {
            Report("Configure the test realm before starting the benchmark.");
            return;
        }

        // The launcher writes the test account's password to an inherited pipe and closes it.
        char password[32] = {};
        if (!std::fgets(password, sizeof(password), stdin)) {
            Report("The benchmark password was unavailable on stdin.");
            return;
        }

        password[std::strcspn(password, "\r\n")] = '\0';
        const size_t length = std::strlen(password);
        if (length && length <= 16) {
            CGlueMgr::LoginServerLogin(account, password);
            s_loginStarted = true;
            Report("Started the standard Dev login.");
        } else {
            Report("The benchmark password had an invalid length.");
        }
        for (volatile char& byte : password) byte = '\0';
    }

    inline void OnCharacterList() {
        if (!s_loginStarted || s_worldRequested) return;
        const REALM_INFO* realm = ClientServices::GetSelectedRealm();
        if (!realm || std::strcmp(realm->m_realmName, Realm())) {
            s_worldRequested = true;
            Report("Stopped because the account connected to a different realm.");
            return;
        }

        const auto count = CCharacterSelection::s_characterList.Count();
        for (uint32_t index = 0; index < count; ++index) {
            const auto& character = CCharacterSelection::s_characterList[index];
            const char* name = character.m_characterInfo.m_name;
            if (std::strcmp(name, Character().name) && std::strcmp(name, Character().fullName)) continue;
            s_worldRequested = true;
            CCharacterSelection::s_selectionIndex = static_cast<int32_t>(index);
            CCharacterSelection::ShowCharacter();
            // No mouse or key ever reaches an automated client, so the idle timer (CGGameUI::Idle,
            // 30 min since the last input event) would log it out right after world entry.
            CSimpleTop::s_eventTime = OsGetAsyncTimeMs();
            CGlueMgr::EnterWorld();
            Report("Requested world entry for the benchmark character.");
            return;
        }

        if (!s_characterRequested) {
            s_characterRequested = true;
            FrameScript_Execute(Character().surnameRequest, "DevClientAutomation", nullptr);
            CHARACTER_CREATE_INFO character{};
            std::memcpy(character.m_name, Character().name, std::strlen(Character().name) + 1);
            character.m_raceID = 2; // Orc
            character.m_classID = Character().classID; // 1 warrior, 3 hunter
            CGlueMgr::CreateCharacter(&character);
            Report("Requested creation of the benchmark character.");
        }
    }
}
