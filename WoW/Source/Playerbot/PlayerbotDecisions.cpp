// The decisions of the realm's bots, compiled for the client. Everything below Shared/ is the server's own source, byte
// for byte (Tools/playerbot/sync.py), and none of its names are seen outside of this file.
#include <algorithm>
#include <any>
#include <array>
#include <chrono>
#include <cinttypes>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "WoW/Source/Playerbot/PlayerbotData.h"
#include "WoW/Source/Playerbot/PlayerbotFight.h"

#ifdef _MSC_VER
#pragma warning(disable : 4005 4018 4100 4101 4189 4244 4245 4267 4305 4456 4457 4458 4505 4702 4800)
#endif

namespace PlayerbotShared {
class ObjectGuid;
}

namespace std {
template <> struct hash<PlayerbotShared::ObjectGuid> { size_t operator()(PlayerbotShared::ObjectGuid const& guid) const; };
}

namespace PlayerbotShared {
#include "PlayerbotHost.h"
#include "PlayerbotPvpCore.cpp"
#include "PlayerbotHost.inl"
#include "PlayerbotFight.inl"
}

size_t std::hash<PlayerbotShared::ObjectGuid>::operator()(PlayerbotShared::ObjectGuid const& guid) const {
    return std::hash<uint64_t>()(guid.GetRawValue());
}

namespace PlayerbotFight {

using namespace PlayerbotShared;

void Begin(PlayerbotData::Source* source, uint32_t seed, bool endless) { Bridge::Begin(source, seed, endless); }
void End() { Bridge::End(); }
void Join(int32_t slot, int32_t team, int32_t classID, int32_t raceID, int32_t tree, Arms arms, Shot shot, float radius, const std::vector<int32_t>& talents, Blade blade) { Bridge::Join(slot, team, classID, raceID, tree, arms, shot, radius, talents, blade); }
void Leave(int32_t slot) { Bridge::Leave(slot); }
bool There(int32_t slot) { return slot >= 0 && slot < MOST && s_players[slot]; }
void Place(int32_t slot, float x, float y, float z, float facing, bool runs, float room) { Bridge::Place(slot, x, y, z, facing, runs, room); }
void Prepare() { Bridge::Prepare(); }
void Occupy(int32_t slot, bool busy) { Bridge::Occupy(slot, busy); }
const std::vector<Event>& Step(uint32_t milliseconds) { return Bridge::Step(milliseconds); }
Order Wants(int32_t slot) { return Bridge::Wants(slot); }
State Look(int32_t slot) { return Bridge::Look(slot); }
const char* TreeOf(int32_t slot) { return Bridge::TreeOf(slot); }
const char* Thought(int32_t slot) { return Bridge::Thought(slot); }

}
