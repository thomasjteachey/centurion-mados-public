#include "WoW/Source/Object/ObjectClient/PlayOfTheGame.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Frame/CSimpleFrame.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/SoundEngine/SoundEngine.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/Net/NetClient/NetClient.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/KillCam.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/PlayOfTheGameClip.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/BattlefieldInfo.h"
#include "WoW/Source/Ui/ChatFrame.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/Ui/VictoryPodium.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowServices/WDataStore.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

// Claude POTG: see PlayOfTheGame.h.

namespace {

constexpr uint32_t kFadeMs = 300;           // to black and from it
constexpr uint32_t kCardMs = 1500;          // the card is up at least this long, and no longer without a clip
constexpr uint32_t kSettleMs = 300;         // the first files are not asked for at once
constexpr uint32_t kLoadMs = 3000;          // the land and the models may take this long
constexpr uint32_t kAfterMs = 2500;         // shown after the last deed ...
constexpr uint32_t kHoldLeastMs = 500;      // ... and at least this long after the last packet
constexpr uint32_t kHoldMostMs = 1500;
constexpr uint32_t kAheadMs = 1200;         // the camera turns to the next one before it happens

enum class State {
    Idle,
    Card,                                   // black: before the stage is set, while it loads, catching up
    Playing,
    Closing                                 // to black, everybody real back on stage, loading their land
};

CVar* s_playOfTheGame;
int32_t s_said = -1;                        // what the realm was last told, -1: nothing

PlayOfTheGameClip s_clip;                   // only who and what until all of it is here; kept until the match is left
PlayOfTheGamePieces s_pieces;
bool s_waiting;                             // a card has come, or is asked for again, and is not up yet
bool s_again;                               // the player has asked for it again: black from the first frame on
bool s_whole;                               // the clip is all here

State s_state = State::Idle;
int32_t s_map = -1;
uint32_t s_since;                           // when the state began
bool s_onStage;                             // the stand-ins are, the real ones are not
uint32_t s_stageSince;
bool s_running;                             // the clip's clock
uint32_t s_started;                         // when that stood at 0
size_t s_next;                              // the first packet that was not handled
uint32_t s_hold;

bool s_camTaken;
C3Vector s_camPosition;
C33Matrix s_camFacing;
bool s_aimed;
C3Vector s_aim;                             // where the camera looks, level
C3Vector s_starAt;
C3Vector s_targetAt;
float s_starHeight = 2.0f;

bool s_own;                                 // the player has turned the camera: from then on only they do
float s_ownYaw;                             // the way it looks then, pitch down as CGCamera's
float s_ownPitch;
C3Vector s_ownPlace;                        // the star's head from it: ahead, right and below, before the zoom
float s_zoom, s_zoomWanted;                 // yards nearer (below 0) or further away than it stands by itself
C3Vector s_ledFrom, s_ledView;              // where it stood by itself last, from the star's head, and the way it looked
constexpr float kNearest = 2.0f, kFarthest = 30.0f;     // from the star's head
constexpr float kSteepest = 1.45f;

const char* s_why = "";                     // self-test harness: why the last one ended
uint32_t s_arrived, s_loadedAfter, s_missing;
bool s_deaf;                                // ... the pieces of the next clips never come

bool s_told = true;                         // the realm knows how it ended (Tell)
bool s_forced;                              // the interface could only be put away by force: an addon has had its hands in it, in combat

bool Enabled() {
    return s_playOfTheGame && s_playOfTheGame->m_intValue != 0;
}

CGUnit_C* Unit(uint64_t guid) {
    return static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(WOWGUID{guid}, TYPEMASK_UNIT, __FILE__, __LINE__));
}

// To the realm, the way our interface does it: a whisper to oneself that it keeps.
bool Whisper(const char* text) {
    const char* name = ClientServices::GetCharacterName();

    if (!name || !*name) {
        return false;
    }

    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_MESSAGECHAT));
    msg.Put(static_cast<uint32_t>(CHAT_MSG_WHISPER));
    msg.Put(static_cast<uint32_t>(0xFFFFFFFF));
    msg.PutString(name);
    msg.PutString(text);
    msg.Finalize();
    ClientServices::Send2(&msg);
    return true;
}

// The realm sends plays to those who want them.
void Say(int32_t wanted) {
    if (Whisper(wanted ? "CCGAMEREQ\tPLAY:1" : "CCGAMEREQ\tPLAY:0")) {
        s_said = wanted;
    }
}

// How it went, once for each time there was a card: for how long the play was seen (ms), how long after the card the clip was
// whole (ms, -1: it is not), whether the interface was put away by force, and why it ended. It is for the realm's log, where
// "I did not see it" can be looked up.
void Tell(const char* why) {
    if (s_told) {
        return;
    }

    s_told = true;
    const uint32_t seen = s_state == State::Playing ? FrameTime::s_curTimeMs - s_since : 0;
    char text[128];
    std::snprintf(text, sizeof(text), "CCGAMEREQ\tPLAYEND:%u:%d:%d:%s", seen, s_whole ? static_cast<int32_t>(s_arrived) : -1, s_forced ? 1 : 0, why);
    Whisper(text);
}

// All of it is here.
void Set(PlayOfTheGameClip&& clip) {
    s_clip = std::move(clip);
    s_whole = true;
    s_arrived = s_waiting ? 0 : FrameTime::s_curTimeMs - s_since;

    // The recording of the play that ended the match stops with it: let the blow land and the body fall.
    const uint32_t last = s_clip.m_keys.empty() ? s_clip.m_to : std::min(s_clip.m_keys.back().first, s_clip.m_to);
    const uint32_t shown = s_clip.m_to - last;
    s_hold = std::clamp(kAfterMs - std::min(shown, kAfterMs), kHoldLeastMs, kHoldMostMs);
}

void Handle(uint16_t opcode, const uint8_t* data, uint32_t size, uint32_t time) {
    WDataStore msg;
    msg.Put(opcode);
    msg.PutData(data, size);
    msg.m_read = 0;
    ClientServices::Connection()->ProcessMessage(time, &msg, 0);
}

// Everything up to `clock` of the clip, each at its own time however long the frame was.
void Run(uint32_t clock) {
    while (s_next < s_clip.m_packets.size() && s_clip.m_packets[s_next].m_time <= clock) {
        const PlayOfTheGameClip::Packet& packet = s_clip.m_packets[s_next++];
        Handle(packet.m_opcode, s_clip.m_data.data() + packet.m_offset, packet.m_size, FrameTime::s_curTimeMs - (clock - packet.m_time));
    }
}

// The stand-ins leave, the real ones are drawn again.
void Strike() {
    if (!s_onStage) {
        return;
    }

    for (const uint64_t guid : s_clip.m_actors) {
        if (ClntObjMgrObjectPtr(WOWGUID{guid}, TYPEMASK_OBJECT, __FILE__, __LINE__)) {
            uint8_t body[9] = {};
            std::memcpy(body, &guid, sizeof(guid));
            Handle(SMSG_DESTROY_OBJECT, body, sizeof(body), FrameTime::s_curTimeMs);
        }
    }

    // What loops has ended with them; the last blows would still ring out over the scoreboard.
    SE2::StopRecentSounds("SFX", FrameTime::s_curTimeMs - s_stageSince, 0.3f);
    s_onStage = false;
}

void GiveCameraBack() {
    CGCamera* camera = s_camTaken ? CGWorldFrame::GetActiveCamera() : nullptr;
    s_camTaken = false;

    if (camera) {
        camera->m_position = s_camPosition;
        camera->m_facing = s_camFacing;
    }
}

void End(const char* why) {
    if (s_state == State::Idle && !s_waiting) {
        return;
    }

    Tell(why);
    Strike();
    s_why = why;
    s_state = State::Idle;
    s_waiting = false;
    s_again = false;
}

// The match is behind the player: nobody asks for its play again.
void Forget(const char* why) {
    End(why);
    s_whole = false;
    s_clip = PlayOfTheGameClip();
    s_pieces = PlayOfTheGamePieces();
}

// There is one to be seen again, or at last when it came too late for the card.
bool Kept() {
    return s_state == State::Idle && !s_waiting && s_whole && Enabled();
}

// To black first; what is behind it by then is already the real world.
void Close(const char* why, bool dark) {
    Tell(why);
    s_why = why;

    if (!s_onStage) {
        End(why);
        return;
    }

    s_state = State::Closing;
    s_since = FrameTime::s_curTimeMs - (dark ? kFadeMs : 0);
}

// The card, as the match ends, and after it the pieces of the clip.
int32_t OnMessage(void*, NETMESSAGE, uint32_t, CDataStore* msg) {
    std::vector<uint8_t> message(msg->m_size > msg->m_read ? msg->m_size - msg->m_read : 0);

    if (!message.empty()) {
        msg->GetData(message.data(), static_cast<uint32_t>(message.size()));
    }

    PlayOfTheGameClip card;
    uint16_t serial = 0;

    if (!Enabled()) {
        return 1;
    }

    if (card.ReadCard(message, serial)) {
        if (s_state == State::Idle && !s_waiting) {
            s_clip = std::move(card);
            s_pieces = PlayOfTheGamePieces(serial);
            s_whole = false;
            s_waiting = true;
            s_forced = false;
            s_why = "waiting";
        }

        return 1;
    }

    // They are also taken when nobody waits for them any more, skipped or the card over first: it can be asked for later.
    if (s_whole || s_deaf || !s_clip.m_star || !s_pieces.Add(message)) {
        return 1;
    }

    std::vector<uint8_t> data(s_pieces.m_size);
    uint32_t size = s_pieces.m_size;
    PlayOfTheGameClip clip;

    if (!zlib_uncompress(data.data(), &size, s_pieces.m_packed.data(), static_cast<uint32_t>(s_pieces.m_packed.size())) && size == data.size() && clip.Read(std::move(data))) {
        Set(std::move(clip));
        s_pieces = PlayOfTheGamePieces();
    } else {
        Close("not a clip", true);
    }

    return 1;
}

void Begin(uint32_t now) {
    KillCam::Stop();                        // one picture of the past at a time
    s_waiting = false;
    s_told = false;
    s_why = "playing";
    s_state = State::Card;
    s_since = now - (s_again ? kFadeMs : 0);
    s_running = false;
    s_next = 0;
    s_aimed = false;
    s_starHeight = 2.0f;
    s_own = false;
    s_zoom = s_zoomWanted = 0.0f;
    s_ledFrom = s_ledView = C3Vector(0.0f, 0.0f, 0.0f);
}

uint32_t Clock() {
    return s_running ? FrameTime::s_curTimeMs - s_started : 0;
}

// How black the picture is.
float Dark() {
    const float part = std::min(static_cast<float>(FrameTime::s_curTimeMs - s_since) / static_cast<float>(kFadeMs), 1.0f);

    switch (s_state) {
        case State::Card:
            return s_onStage ? 1.0f : part;
        case State::Playing:
            return 1.0f - part;
        case State::Closing:
            return part;
        default:
            return s_again ? 1.0f : 0.0f;
    }
}

// Who it is about at that moment: the last one it has turned to, the first one before that.
uint64_t TargetAt(uint32_t clock) {
    uint64_t target = 0;

    for (const auto& key : s_clip.m_keys) {
        if (!target || key.first <= clock + kAheadMs) {
            target = key.second;
        }
    }

    return target;
}

bool HasPlayer(const WOWGUID& guid) {
    return guid.m_guid && !(guid.m_guid >> 48);
}

// CenturionPlayOfTheGame("state"): "off", "idle" or "playing", then how black the picture is (0 to 1), whether the player
// has moved the camera, and whether there is one to be seen again.
// CenturionPlayOfTheGame("play"): the star's name and class, whether it is a bot, then the reason, its number, the name
// of whom it was about and what is carried in this match (BattlegroundPlayScore.h, BattlegroundPlayClip.h).
// CenturionPlayOfTheGame("stop", why): straight to the scoreboard. Why, for the realm's log: "scores", "leave" (the two buttons) or
// "interface" (it is back: Escape, Alt-Z).
// CenturionPlayOfTheGame("replay"): once more from the card on, if there is one. Then as "state".
int32_t Script_PlayOfTheGame(lua_State* L) {
    const char* command = lua_tolstring(L, 1, nullptr);

    if (command && !strcmp(command, "stop")) {
        if (s_waiting || s_state == State::Card || s_state == State::Playing) {
            const char* asked = lua_tolstring(L, 2, nullptr);
            const char* why = "stopped";

            for (const auto& [word, reason] : { std::pair{"scores", "stopped for the scores"}, std::pair{"leave", "stopped to leave"}, std::pair{"interface", "the interface came back"} }) {
                if (asked && !strcmp(asked, word)) {
                    why = reason;
                }
            }

            Close(why, s_state == State::Card);
        }
    } else if (command && !strcmp(command, "replay")) {
        if (Kept()) {
            s_waiting = s_again = true;
            s_forced = false;
        }
    } else if (command && !strcmp(command, "play")) {
        if (s_state == State::Idle && !s_waiting) {
            return 0;
        }

        lua_pushstring(L, s_clip.m_starName.c_str());
        lua_pushnumber(L, s_clip.m_class);
        lua_pushboolean(L, s_clip.m_bot);
        lua_pushnumber(L, s_clip.m_reason);
        lua_pushnumber(L, s_clip.m_value);
        lua_pushstring(L, s_clip.m_targetName.c_str());
        lua_pushnumber(L, s_clip.m_carried);
        return 7;
    }

    lua_pushstring(L, s_state != State::Idle || s_waiting ? "playing" : Enabled() ? "idle" : "off");
    lua_pushnumber(L, Dark());
    lua_pushboolean(L, s_own || s_zoomWanted != 0.0f);
    lua_pushboolean(L, Kept());
    return 4;
}

// CenturionShowInterface(shown): UIParent goes away or comes back, for the Play of the Game and the victory podium. Not by its own
// Hide(): it has the action bars in it, so that is refused in combat to code an addon has had its hands in, and as the match ends the
// player is still in combat. Away only once a match is decided: nobody else gets round that rule with it. Back at any time.
int32_t Script_ShowInterface(lua_State* L) {
    CSimpleFrame* interface_ = CGGameUI::m_UISimpleParent;
    const bool shown = lua_toboolean(L, 1) != 0;
    const bool showing = s_waiting || s_state != State::Idle;

    if (!interface_ || (!shown && !showing && !CGBattlefieldInfo::m_mapDone)) {
        return 0;
    }

    if (!shown && showing && interface_->m_isShown && !interface_->ProtectedFunctionsAllowed()) {
        s_forced = true;
    }

    const char* taint = lua_tainted;
    lua_tainted = nullptr;

    if (shown) {
        interface_->Show();
    } else {
        interface_->Hide();
    }

    lua_tainted = taint;
    return 0;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness. MadosQAPlayOfTheGame(): why it ended or how it goes, the clip's clock, from, to, its size, its
// packets, how many were handled, its stand-ins, how many of them are here, how long the land took to load (ms), how
// many were missing when the picture began, then the camera's, the star's and the target's place, what the realm was
// told, how long after the card the clip was whole (ms), whether the player has turned the camera, and whether the interface
// was put away by force.
// MadosQAPlayOfTheGame("late"): from now on it never is; ("in time"): it is again. ("turn", x, y): the mouse moved that far
// with a button held.
int32_t Script_QaPlayOfTheGame(lua_State* L) {
    const CGCamera* camera = CGWorldFrame::GetActiveCamera();

    if (const char* command = lua_tolstring(L, 1, nullptr)) {
        if (!strcmp(command, "turn")) {
            CGWorldFrame::GetActiveCamera()->UpdateFreeLookFacing(static_cast<float>(lua_tonumber(L, 2)), static_cast<float>(lua_tonumber(L, 3)), nullptr);
        } else {
            s_deaf = !strcmp(command, "late");
        }
    }

    int32_t here = 0;

    for (const uint64_t guid : s_clip.m_actors) {
        here += ClntObjMgrObjectPtr(WOWGUID{guid}, TYPEMASK_OBJECT, __FILE__, __LINE__) ? 1 : 0;
    }

    lua_pushstring(L, s_why);

    for (const size_t number : { static_cast<size_t>(Clock()), static_cast<size_t>(s_clip.m_from), static_cast<size_t>(s_clip.m_to), s_clip.m_data.size(),
             s_clip.m_packets.size(), s_next, s_clip.m_actors.size(), static_cast<size_t>(here), static_cast<size_t>(s_loadedAfter), static_cast<size_t>(s_missing) }) {
        lua_pushnumber(L, static_cast<double>(number));
    }

    for (const C3Vector& at : { camera ? camera->m_position : C3Vector(0.0f, 0.0f, 0.0f), s_starAt, s_targetAt }) {
        lua_pushnumber(L, at.x);
        lua_pushnumber(L, at.y);
        lua_pushnumber(L, at.z);
    }

    lua_pushnumber(L, s_said);
    lua_pushnumber(L, s_arrived);
    lua_pushboolean(L, s_own);
    lua_pushboolean(L, s_forced);
    return 24;
}
#endif

} // namespace

void PlayOfTheGame::RegisterCVars() {
    if (!s_playOfTheGame) {
        s_playOfTheGame = CVar::Register("playOfTheGame", "Claude POTG: when a battleground or arena ends, show its best moment once more (0 = off)", 0, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void PlayOfTheGame::RegisterScripts() {
    FrameScript_RegisterFunction("CenturionPlayOfTheGame", &Script_PlayOfTheGame);
    FrameScript_RegisterFunction("CenturionShowInterface", &Script_ShowInterface);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAPlayOfTheGame", &Script_QaPlayOfTheGame);
#endif
    ClientServices::SetMessageHandler(SMSG_PROFILE_DATA_RESPONSE, OnMessage, nullptr);
}

void PlayOfTheGame::Leave() {
    GiveCameraBack();
    s_told = true;                          // not on the way out
    Forget("left the world");
    s_map = -1;
    s_said = -1;
}

void PlayOfTheGame::Frame() {
    GiveCameraBack();
    const int32_t map = World::QueryMapId();

    if (!ClntObjMgrGetActivePlayerObj()) {
        s_told = true;
        Forget("no player");
        return;
    }

    if (map != s_map) {
        Forget("another world");
        s_map = map;
    }

    if (s_said != (Enabled() ? 1 : 0)) {
        Say(Enabled() ? 1 : 0);
    }

    if (!Enabled()) {
        End("off");
        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;

    if (s_waiting && s_state == State::Idle) {
        Begin(now);
    }

    switch (s_state) {
        case State::Idle:
            break;

        case State::Card: {
            const uint32_t up = now - s_since;

            if (!s_onStage) {
                if (up >= kFadeMs && s_whole && !VictoryPodium::IsUp()) {
                    // Black: whoever is there from the start comes on, and the land there is loaded from this frame on.
                    s_onStage = true;
                    s_stageSince = now;
                    s_starAt = s_targetAt = C3Vector(s_clip.m_place[0], s_clip.m_place[1], s_clip.m_place[2]);
                    Run(0);
                } else if (up >= kCardMs) {
                    Close("came too late", true);       // a slow connection: on to the scores and the podium
                }

                break;
            }

            if (!s_running) {
                const uint32_t loading = now - s_stageSince;
                const bool loaded = loading >= kSettleMs && !AsyncFileReadIsReading();

                if (!(loaded || loading >= kLoadMs) || up + s_clip.m_from < kCardMs) {
                    break;
                }

                s_loadedAfter = loading;
                s_running = true;
                s_started = now;
            }

            // What happened just before is caught up with at its own pace, unseen.
            Run(Clock());

            if (Clock() >= s_clip.m_from) {
                s_missing = 0;

                for (const uint64_t guid : s_clip.m_actors) {
                    s_missing += ClntObjMgrObjectPtr(WOWGUID{guid}, TYPEMASK_OBJECT, __FILE__, __LINE__) ? 0 : 1;
                }

                if (!Unit(s_clip.m_star)) {
                    s_whole = false;        // nor would they the next time
                    Close("the star did not come", true);
                    break;
                }

                s_state = State::Playing;
                s_since = now;
            }

            break;
        }

        case State::Playing:
            Run(std::min(Clock(), s_clip.m_to));

            if (Clock() >= s_clip.m_to + s_hold) {
                Close("over", false);
            }

            break;

        case State::Closing: {
            if (now - s_since < kFadeMs) {
                break;
            }

            if (s_onStage) {
                Strike();
                s_stageSince = now;
                break;
            }

            const uint32_t loading = now - s_stageSince;

            if ((loading >= kSettleMs && !AsyncFileReadIsReading()) || loading >= kLoadMs) {
                End(s_why);
            }

            break;
        }
    }
}

bool PlayOfTheGame::Showing() {
    return s_onStage;
}

bool PlayOfTheGame::IsStandIn(const WOWGUID& guid) {
    return s_state != State::Idle && guid.m_guid && std::find(s_clip.m_actors.begin(), s_clip.m_actors.end(), guid.m_guid) != s_clip.m_actors.end();
}

int32_t PlayOfTheGame::Pose(CGObject_C* object, int32_t visible) {
    if (!s_onStage || !visible) {
        return visible;
    }

    const uint32_t type = object->m_obj->m_type;

    if (type & (TYPEMASK_PLAYER | TYPEMASK_CORPSE)) {
        return IsStandIn(object->m_obj->m_guid) ? visible : 0;
    }

    if (!(type & TYPEMASK_UNIT) || IsStandIn(object->m_obj->m_guid)) {
        return visible;
    }

    // Pets and totems go with their masters, and whoever has a stand-in. Guards and spirit healers stay.
    const CGUnitData* unit = static_cast<CGUnit_C*>(object)->m_unit;

    if (HasPlayer(unit->m_unitFieldCharmedby) || HasPlayer(unit->m_unitFieldSummonedby) || HasPlayer(unit->m_unitFieldCreatedby)) {
        return 0;
    }

    return std::find(s_clip.m_creatures.begin(), s_clip.m_creatures.end(), object->m_obj->m_guid.m_guid) == s_clip.m_creatures.end() ? visible : 0;
}

void PlayOfTheGame::PlaceWorld(C3Vector* position) {
    if (s_onStage) {
        *position = s_starAt;
    }
}

bool PlayOfTheGame::Turn(float yaw, float pitch) {
    if (!s_onStage) {
        return false;
    }

    if (s_state != State::Playing || (yaw == 0.0f && pitch == 0.0f)) {
        return true;
    }

    if (!s_own) {
        const float level = sqrtf(s_ledView.x * s_ledView.x + s_ledView.y * s_ledView.y);

        if (level < 0.01f) {
            return true;        // not placed once yet
        }

        // On from where it is, without a jump.
        s_own = true;
        s_ownYaw = atan2f(s_ledView.y, s_ledView.x);
        s_ownPitch = atan2f(-s_ledView.z, level);
        const float c = cosf(s_ownYaw), s = sinf(s_ownYaw), cp = cosf(s_ownPitch), sp = sinf(s_ownPitch);
        const C3Vector& from = s_ledFrom;
        s_ownPlace.x = -(from.x * c * cp + from.y * s * cp - from.z * sp);
        s_ownPlace.y = -(from.x * s - from.y * c);
        s_ownPlace.z = from.x * c * sp + from.y * s * sp + from.z * cp;
    }

    s_ownYaw = remainderf(s_ownYaw + yaw, 6.2831853f);
    s_ownPitch = std::clamp(s_ownPitch + pitch, -kSteepest, kSteepest);
    return true;
}

bool PlayOfTheGame::Zoom(float yards) {
    if (!s_onStage) {
        return false;
    }

    if (s_state == State::Playing) {
        const float stands = sqrtf(s_ledFrom.x * s_ledFrom.x + s_ledFrom.y * s_ledFrom.y + s_ledFrom.z * s_ledFrom.z);
        s_zoomWanted = std::clamp(s_zoomWanted + yards, kNearest - stands, kFarthest - stands);
    }

    return true;
}

void PlayOfTheGame::PlaceCamera(CGCamera* camera) {
    if (!s_onStage || !camera) {
        return;
    }

    CGUnit_C* star = Unit(s_clip.m_star);
    CGUnit_C* target = Unit(TargetAt(Clock()));

    if (star) {
        s_starAt = star->GetPosition();
        s_starHeight = std::clamp(star->m_movementData.m_collisionHeight, 1.0f, 7.0f);

        if (star->m_worldObject) {
            CWorldScene::SetCameraTarget(star->m_worldObject, WOWGUID{ star->GetTransportGUID() });
        }
    }

    if (target && target != star) {
        s_targetAt = target->GetPosition();
    }

    C3Vector aim(s_targetAt.x - s_starAt.x, s_targetAt.y - s_starAt.y, 0.0f);
    float length = sqrtf(aim.x * aim.x + aim.y * aim.y);
    const bool watches = target && target != star && length > 0.5f && length < 60.0f;

    // Nobody to look at, or standing in each other: the way the star faces.
    if (watches) {
        aim.x /= length;
        aim.y /= length;
    } else {
        const float facing = star ? star->GetFacing() : 0.0f;
        aim = C3Vector(cosf(facing), sinf(facing), 0.0f);
        length = 10.0f;
    }

    const float elapsed = CGWorldFrame::s_currentWorldFrame ? std::clamp(CGWorldFrame::s_currentWorldFrame->m_elapsedSec, 0.0f, 0.25f) : 0.0f;

    if (s_aimed && s_state == State::Playing) {
        const float part = 1.0f - expf(-3.5f * elapsed);
        const float x = s_aim.x + (aim.x - s_aim.x) * part;
        const float y = s_aim.y + (aim.y - s_aim.y) * part;
        const float size = sqrtf(x * x + y * y);

        if (size > 0.05f) {
            aim = C3Vector(x / size, y / size, 0.0f);
        }
    }

    s_aim = aim;
    s_aimed = true;

    // Behind the star and a little above, to the right, far enough back to see what is done to whom. On a slope it goes
    // round with the view, or the star would sink out of the picture.
    const float drop = watches ? s_targetAt.z - s_starAt.z : 0.0f;
    const float slope = std::clamp(atan2f(drop, std::max(length, 8.0f)), -0.5f, 0.5f);
    const float reach = 4.6f + s_starHeight * 1.1f;
    const float back = reach * cosf(slope);
    const float side = 0.4f + s_starHeight * 0.45f;
    const C3Vector head(s_starAt.x, s_starAt.y, s_starAt.z + s_starHeight * 0.95f);
    C3Vector eye(head.x - aim.x * back + aim.y * side, head.y - aim.y * back - aim.x * side, head.z + 0.75f * s_starHeight - reach * sinf(slope));
    const float ahead = std::clamp(length * 0.5f, 3.0f, 12.0f);
    C3Vector focus(head.x + aim.x * ahead, head.y + aim.y * ahead, head.z - 0.25f * s_starHeight + std::clamp(drop, -20.0f, 20.0f) * ahead / std::max(length, 8.0f));

    // As the player wants it: turned about the star, who stays where they are in the picture, and nearer or further away.
    C3Vector from(eye.x - head.x, eye.y - head.y, eye.z - head.z);

    if (!s_own) {
        s_ledFrom = from;
        s_ledView = C3Vector(focus.x - eye.x, focus.y - eye.y, focus.z - eye.z);
    } else {
        const float c = cosf(s_ownYaw), s = sinf(s_ownYaw), cp = cosf(s_ownPitch), sp = sinf(s_ownPitch);
        const C3Vector& place = s_ownPlace;
        from = C3Vector(-place.x * c * cp - place.y * s + place.z * c * sp, -place.x * s * cp + place.y * c + place.z * s * sp, place.x * sp + place.z * cp);
    }

    s_zoom += (s_zoomWanted - s_zoom) * (1.0f - expf(-10.0f * elapsed));
    const float stands = std::max(sqrtf(from.x * from.x + from.y * from.y + from.z * from.z), 0.1f);
    const float scale = std::clamp(stands + s_zoom, kNearest, kFarthest) / stands;
    eye = C3Vector(head.x + from.x * scale, head.y + from.y * scale, head.z + from.z * scale);

    C3Vector hit;
    float fraction = 1.0f;

    if (World::Intersect(head, eye, &hit, &fraction, 0x100171, nullptr)) {
        const float part = std::max(fraction - 0.12f, 0.08f);
        eye = C3Vector(head.x + (eye.x - head.x) * part, head.y + (eye.y - head.y) * part, head.z + (eye.z - head.z) * part);
    }

    if (s_own) {
        focus = C3Vector(eye.x + cosf(s_ownYaw) * cosf(s_ownPitch), eye.y + sinf(s_ownYaw) * cosf(s_ownPitch), eye.z - sinf(s_ownPitch));
    }

    s_camPosition = camera->m_position;
    s_camFacing = camera->m_facing;
    s_camTaken = true;
    camera->SetPositionAndTargetWithRoll(eye, focus, 0.0f);
    camera->CheckUnderwater();
}
