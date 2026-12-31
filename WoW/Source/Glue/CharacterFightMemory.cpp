#include "WoW/Source/Glue/CharacterFightMemory.h"
#include <cstdio>
#include <cstring>
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/WowServices/RealmConnection.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace {

constexpr const char* LIST_FILE = "WTF\\CharacterFight.bin";
constexpr const char* TRIES_FILE = "WTF\\CharacterFight.try";
constexpr const char* BUILD = __DATE__ " " __TIME__;
constexpr uint32_t MAGIC = 0x31544643;      // CFT1
constexpr uint32_t MOST = 64;
constexpr int32_t MOST_TRIES = 2;

struct Header {
    uint32_t magic;
    uint32_t size;              // of one character: another build may have another record
    uint32_t count;
    uint32_t who;               // the account and the realm
    uint32_t sum;
};

std::vector<CHARACTER_INFO> s_list;
uint32_t s_who;
bool s_trying;

uint32_t Sum(const std::vector<CHARACTER_INFO>& list) {
    uint32_t sum = 2166136261u;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(list.data());

    for (size_t i = 0; i < list.size() * sizeof(CHARACTER_INFO); i++) {
        sum = (sum ^ bytes[i]) * 16777619u;
    }

    return sum;
}

uint32_t Who() {
    const char* account = ClientServices::GetAccountName();
    const char* realm = ClientServices::GetSelectedRealmName();
    return SStrHash(account ? account : "", 0, 0) * 31u + SStrHash(realm ? realm : "", 0, 0);
}

int32_t Tries() {
    char line[80] = {};
    int32_t tries = 0;

    if (FILE* file = std::fopen(TRIES_FILE, "r")) {
        const size_t length = std::strlen(BUILD);

        if (std::fgets(line, sizeof(line), file) && !std::strncmp(line, BUILD, length)) {
            std::sscanf(line + length, "%d", &tries);
        }

        std::fclose(file);
    }

    return tries;
}

}

void CharacterFightMemory::Keep() {
    auto& shown = CCharacterSelection::s_characterList;
    std::vector<CHARACTER_INFO> list;

    for (uint32_t i = 0; i < shown.Count() && i < MOST; i++) {
        list.push_back(shown[i].m_characterInfo);
    }

    const uint32_t who = Who();

    if (list.empty() || (who == s_who && list.size() == s_list.size() && !std::memcmp(list.data(), s_list.data(), list.size() * sizeof(CHARACTER_INFO)))) {
        return;
    }

    s_list = list;
    s_who = who;

    if (FILE* file = std::fopen(LIST_FILE, "wb")) {
        const Header header = {MAGIC, sizeof(CHARACTER_INFO), static_cast<uint32_t>(list.size()), who, Sum(list)};
        std::fwrite(&header, sizeof(header), 1, file);
        std::fwrite(list.data(), sizeof(CHARACTER_INFO), list.size(), file);
        std::fclose(file);
    }
}

bool CharacterFightMemory::Recall(std::vector<CHARACTER_INFO>& list) {
    if (s_list.empty()) {
        if (FILE* file = std::fopen(LIST_FILE, "rb")) {
            Header header = {};

            if (std::fread(&header, sizeof(header), 1, file) == 1 && header.magic == MAGIC && header.size == sizeof(CHARACTER_INFO) && header.count && header.count <= MOST) {
                std::vector<CHARACTER_INFO> read(header.count);

                if (std::fread(read.data(), sizeof(CHARACTER_INFO), read.size(), file) == read.size() && Sum(read) == header.sum) {
                    s_list = read;
                    s_who = header.who;
                }
            }

            std::fclose(file);
        }
    }

    list = s_list;
    return !list.empty();
}

bool CharacterFightMemory::Fits() {
    return !s_list.empty() && s_who == Who();
}

bool CharacterFightMemory::MayTry() {
    return Tries() < MOST_TRIES;
}

void CharacterFightMemory::Began() {
    const int32_t tries = Tries() + 1;

    if (FILE* file = std::fopen(TRIES_FILE, "w")) {
        std::fprintf(file, "%s %d\n", BUILD, tries);
        std::fclose(file);
        s_trying = true;
    }
}

void CharacterFightMemory::EndedWell() {
    if (s_trying) {
        std::remove(TRIES_FILE);
        s_trying = false;
    }
}
