#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_SWINGGUARDCORE_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_SWINGGUARDCORE_H

#include <array>
#include <cstdint>

// The rules of SwingGuard.h without the client around them, so they can be tested on their own.
// Ported from the 3.3.5 client's DLL (clientedits, AnimSpeedFix.cpp and trace.h), where the numbers
// were measured:
//
//  - A melee swing and a spell animation use the same track of the model. A proc's cast animation
//    came 0.2 to 0.7 ms after the swing it belongs to, so the swing was gone before a frame showed it.
//    An interrupt by movement came 40 to 280 ms later: the swing was seen, and that one is left alone.
//  - While its unit moves, a swing plays on the torso only. The client then starts the same swing
//    again on the whole body 183 to 214 ms later, with no attack behind it.
class SwingGuardCore {
    public:
        static constexpr double ProtectMs = 20.0;
        static constexpr double ReplayMinMs = 120.0;
        static constexpr double ReplayMaxMs = 300.0;
        static constexpr double CauseMs = 60.0;

        enum class Track { Body, Torso, Other };

        // A message that means an attack or a spell really happened.
        void OnCombatMessage(double nowMs) {
            this->m_lastMessageMs = nowMs;
        }

        // True when this animation must not start. Otherwise it is taken to start now.
        bool Drop(const void* model, Track track, uint32_t sequenceId, double nowMs) {
            // Arms and head have tracks of their own (drawing a weapon, for one).
            if (track == Track::Other) {
                return false;
            }

            Swing* swing = this->Find(model);

            if (!IsAttack(sequenceId)) {
                // A swing on the torso is hidden only by the torso, one on the body by both.
                return swing && nowMs - swing->startMs < ProtectMs && (track == Track::Torso || !swing->torso)
                    && !AlwaysPlays(sequenceId);
            }

            if (swing && swing->torso && track == Track::Body && swing->sequenceId == sequenceId) {
                const double age = nowMs - swing->startMs;

                if (age >= ReplayMinMs && age < ReplayMaxMs && nowMs - this->m_lastMessageMs > CauseMs) {
                    return true;
                }
            }

            if (!swing) {
                swing = this->Oldest();
            }

            *swing = { model, nowMs, sequenceId, track == Track::Torso };
            return false;
        }

    private:
        struct Swing {
            const void* model = nullptr;
            double startMs = -1.0e9;
            uint32_t sequenceId = 0;
            bool torso = false;
        };

        static bool IsAttack(uint32_t sequenceId) {
            switch (sequenceId) {
                case 16: case 17: case 18: case 19: // unarmed, one hand, two hands, two hands loose
                case 46: case 49: case 107:         // bow, rifle, thrown
                case 85: case 86:                   // pierce, two hands loose pierce
                case 87: case 88: case 117:         // off hand, off hand pierce, off hand unarmed
                case 482:                           // joust
                    return true;

                default:
                    return false;
            }
        }

        // Standing up from anything, death, knockdown and stun win over a swing, and so does taking an
        // animation away (0xFFFFFFFF).
        static bool AlwaysPlays(uint32_t sequenceId) {
            switch (sequenceId) {
                case 0: case 1: case 6: case 7: case 14: case 466: case 467:
                    return true;

                default:
                    return sequenceId >= 1024;
            }
        }

        Swing* Find(const void* model) {
            for (Swing& swing : this->m_swings) {
                if (swing.model == model) {
                    return &swing;
                }
            }

            return nullptr;
        }

        Swing* Oldest() {
            Swing* oldest = &this->m_swings[0];

            for (Swing& swing : this->m_swings) {
                if (swing.startMs < oldest->startMs) {
                    oldest = &swing;
                }
            }

            return oldest;
        }

        std::array<Swing, 64> m_swings;
        double m_lastMessageMs = -1.0e9;
};

#endif
