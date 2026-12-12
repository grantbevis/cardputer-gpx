#pragma once

struct ControlLock {
    bool locked = false;
    bool waitForRelease = false;
    unsigned progress = 0;

    int unlockKey = -1;
    static constexpr int released = -1;
    static constexpr int chord = -2;

    // A physical key position works even for modifiers and nonprinting keys.
    bool consume(int key, bool isL, bool editing) {
        if (key == released) {
            waitForRelease = false;
            return false;
        }
        if (locked && key == chord) {
            progress = 0;
            waitForRelease = true;
            return true;
        }
        if (waitForRelease) return true;
        if (!locked) {
            if (editing || !isL || key == chord) return false;
            locked = true;
            progress = 0;
        } else {
            if (key != unlockKey) progress = 0;
            unlockKey = key;
            if (++progress == 3) {
                locked = false;
                progress = 0;
            }
        }
        waitForRelease = true;
        return true;
    }
};
