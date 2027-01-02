#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/Glue/CGlueMgr.h"
#include "WoW/Source/Glue/CharacterFight.h"
#include "WoW/Source/Glue/CharacterFightMap.h"
#include "WoW/Source/Glue/CharacterRoster.h"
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
        // Made on the creation screen itself, by the body shape test's MADOS_DEV_GLUE_SCRIPT.
        {"Madosshape", "Madosshape Benchmark", "CenturionGlueRequest('SURNAME\\tMadosshape\\tBenchmark')", 1},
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
        // MADOS_DEV_LOGIN_AFTER: the seconds somebody takes to type a password. Two pictures of the login screen are taken
        // meanwhile, after a third and after two thirds.
        static const uint32_t s_seen = OsGetAsyncTimeMs();
        static uint32_t s_pictures = 0;
        const char* after = std::getenv("MADOS_DEV_LOGIN_AFTER");
        const uint32_t wait = after ? static_cast<uint32_t>(std::atoi(after)) * 1000u : 0;
        const uint32_t seen = OsGetAsyncTimeMs() - s_seen;
        if (seen < wait) {
            if (s_pictures < 2 && seen > wait * (s_pictures + 1) / 3) {
                s_pictures++;
                FrameScript_Execute("Screenshot()", "DevLogin", nullptr);
            }
            return;
        }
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

    // MADOS_DEV_GLUE_SCRIPT names a Lua file to run on the character list instead of entering the world.
    inline bool RunGlueScript() {
        const char* path = std::getenv("MADOS_DEV_GLUE_SCRIPT");
        FILE* file = path && *path ? std::fopen(path, "rb") : nullptr;
        if (!file) return false;
        std::string script;
        char part[4096];
        while (const size_t read = std::fread(part, 1, sizeof(part), file)) script.append(part, read);
        std::fclose(file);
        CSimpleTop::s_eventTime = OsGetAsyncTimeMs();
        Report("Running the glue script.");
        FrameScript_Execute(script.c_str(), "DevGlueScript", nullptr);
        return true;
    }

    // Glue scripts have no saved variables to log to: DevGlueReport(text) writes to the automation log.
    inline int32_t Script_DevGlueReport(lua_State* L) {
        if (const char* text = lua_tolstring(L, 1, nullptr)) Report(text);
        return 0;
    }

    // DevGlueList("race sex class name", ...): that list on the screen in place of the server's, everybody in the first
    // character's gear. It is this client's own picture of the list; nothing is made, and nobody of it can log in.
    inline int32_t Script_DevGlueList(lua_State* L) {
        auto& list = CCharacterSelection::s_characterList;
        if (!list.Count()) return 0;
        const CHARACTER_INFO first = list[0].m_characterInfo;
        CharacterRoster::Reset();
        list.SetCount(0);
        for (int32_t i = 1; i <= lua_gettop(L); ++i) {
            unsigned race = 0, sex = 0, unitClass = 0;
            char name[48] = {};
            const char* text = lua_tolstring(L, i, nullptr);
            if (!text || std::sscanf(text, "%u %u %u %47s", &race, &sex, &unitClass, name) != 4) continue;
            CHARACTER_INFO& info = list.New()->m_characterInfo;
            info = first;
            info.m_guid.m_guid += 0x10000000u + static_cast<uint32_t>(i);
            std::memcpy(info.m_name, name, sizeof(name));
            info.m_raceID = static_cast<uint8_t>(race);
            info.m_sexID = static_cast<uint8_t>(sex);
            info.m_classID = static_cast<uint8_t>(unitClass);
            info.m_skinColorID = info.m_faceID = info.m_hairStyleID = info.m_hairColorID = info.m_facialHairStyleID = 0;
        }
        CCharacterSelection::s_selectionIndex = 0;
        CCharacterSelection::ShowCharacter();
        FrameScript_Execute("CharacterSelect_OnEvent(CharacterSelect, 'CHARACTER_LIST_UPDATE')", "DevGlueList", nullptr);
        return 0;
    }

    // DevCharacterScreen([screen, battleground, field of the fight]): sets the character screen's options (see CharacterRoster::Choose) and
    // shows them at once. Returns how many of the group stand there.
    inline int32_t Script_DevCharacterScreen(lua_State* L) {
        if (lua_isnumber(L, 1)) {
            CVar::Lookup("characterGroup")->Set(lua_tolstring(L, 1, nullptr), true, false, false, true);
            CVar::Lookup("characterPlace")->Set(lua_isnumber(L, 2) ? lua_tolstring(L, 2, nullptr) : "0", true, false, false, true);
            if (lua_isnumber(L, 3)) CVar::Lookup("characterFight")->Set(lua_tolstring(L, 3, nullptr), true, false, false, true);
            CharacterRoster::Reset();
            CharacterRoster::Choose();
            FrameScript_Execute("CharacterSelect_SelectCharacter(CharacterSelect.selectedIndex, 1)", "DevCharacterScreen", nullptr);
        }
        lua_pushnumber(L, CharacterRoster::Standing());
        return 1;
    }

    // DevCharacterFight(): what has happened in the fight behind the character screen (CharacterFight::Report). With an away,
    // an angle and a height the camera looks at the whole field from there (CharacterFight::Overlook), with 0 no longer.
    inline int32_t Script_DevCharacterFight(lua_State* L) {
        if (lua_gettop(L) > 0) {
            CharacterFight::Overlook(static_cast<float>(lua_tonumber(L, 1)), static_cast<float>(lua_tonumber(L, 2)), static_cast<float>(lua_tonumber(L, 3)));
        }

        lua_pushstring(L, CharacterFight::Report());
        return 1;
    }

    // DevCharacterFightReads(what): as if files were being read without end (CharacterFightMap::Pretend).
    inline int32_t Script_DevCharacterFightReads(lua_State* L) {
        CharacterFightMap::Pretend(static_cast<int32_t>(lua_tonumber(L, 1)));
        return 0;
    }

    // With MADOS_DEV_GLUE_AFTER_WORLD as well, the glue script runs when the character has been in the world and logged out,
    // with 2 every time it has.
    inline bool s_backRequested = false;
    inline bool GlueScriptWaits() {
        return std::getenv("MADOS_DEV_GLUE_SCRIPT") && std::getenv("MADOS_DEV_GLUE_AFTER_WORLD") && !s_backRequested;
    }

    inline void StartGlueScript() {
        FrameScript_RegisterFunction("DevGlueReport", &Script_DevGlueReport);
        FrameScript_RegisterFunction("DevGlueList", &Script_DevGlueList);
        FrameScript_RegisterFunction("DevCharacterScreen", &Script_DevCharacterScreen);
        FrameScript_RegisterFunction("DevCharacterFight", &Script_DevCharacterFight);
        FrameScript_RegisterFunction("DevCharacterFightReads", &Script_DevCharacterFightReads);
        if (!RunGlueScript()) Report("The glue script could not be read.");
    }

    inline void OnCharacterList() {
        if (s_loginStarted && s_worldRequested && GlueScriptWaits()) {
            s_backRequested = std::strcmp(std::getenv("MADOS_DEV_GLUE_AFTER_WORLD"), "2") != 0;
            StartGlueScript();
            return;
        }

        if (!s_loginStarted || s_worldRequested) return;
        const REALM_INFO* realm = ClientServices::GetSelectedRealm();
        if (!realm || std::strcmp(realm->m_realmName, Realm())) {
            s_worldRequested = true;
            Report("Stopped because the account connected to a different realm.");
            return;
        }

        if (std::getenv("MADOS_DEV_GLUE_SCRIPT") && !GlueScriptWaits()) {
            s_worldRequested = true;
            StartGlueScript();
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
