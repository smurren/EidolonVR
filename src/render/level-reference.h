#pragma once
#include <atomic>
#include <cstdint>
#include <xinput.h>

namespace controls {
// WinDrv sees the filtered buttons on its original slot-zero poll. Hold
// only the possible toggleRun edge while the other thumb joins.
struct ThumbChord {
    enum Phase { idle, pending, standalone, chord, releasedOnly } phase=idle;
    DWORD began=0;
    bool poll(WORD& buttons,DWORD now,bool eligible) {
        constexpr WORD left=XINPUT_GAMEPAD_LEFT_THUMB, both=left|XINPUT_GAMEPAD_RIGHT_THUMB;
        const WORD down=buttons&both;
        if (phase==standalone) {
            if (!(down&left)) phase=idle;
            return false;
        }
        if (phase==releasedOnly || !eligible) {
            phase=down?releasedOnly:idle;
            buttons&=~both;
            return false;
        }
        if (phase==idle) {
            if (!(down&left)) return false;
            phase=pending;
            began=now;
        }
        if (phase==pending) {
            if (down==both && now-began<=120) {
                phase=chord;
                began=now;
            } else if (!(down&left) || now-began>=120 || (buttons&~both)) {
                // A short standalone tap still gets one complete press.
                phase=(down&left)?standalone:idle;
                buttons|=left;
                return false;
            } else {
                buttons&=~left;
                return false;
            }
        }
        buttons&=~both;
        if (buttons || down!=both) {
            phase=down?releasedOnly:idle;
            return false;
        }
        if (now-began<650) return false;
        phase=releasedOnly;
        return true;
    }
};
struct Rotation { int pitch,yaw,roll; };
// The outer stack owns one POV output, populated AFTER each getter call.
// Consume the ticket only at the immediately following inverse rotation call.
inline const Rotation* expected=nullptr;
inline unsigned eye=0;
inline Rotation heading{},stock{};
inline int stickY=0,stickRX=0;
inline std::atomic<unsigned> leveled[2]{}, changedYaw{}, cursorSteps{}, clicks{}, backs{};
inline std::atomic<LONGLONG> pointerStamp{};
inline std::atomic<unsigned> menuGeneration{}, shownGeneration{};
inline std::atomic<unsigned> centerGeneration{},centers{},toggles{};
inline std::atomic<unsigned> readsXY{},presses{};
inline std::atomic<bool> installed{};
inline std::atomic<bool> atTitle{};
inline std::atomic<bool> trackingTrial{},recenterRequest{},inputReady{};
inline const void* stockLocation=nullptr;
inline float camera[3]{};
inline std::atomic<bool> titleCentered{};
inline std::atomic<unsigned> titleBlocked{},titleEligible{},titleMotion{};
inline SRWLOCK fixtureGate=SRWLOCK_INIT;
inline void (__cdecl* fixturePad)(void*,float)=nullptr;
inline BOOL (__cdecl* fixtureFocus)(POINT*)=nullptr;
}
