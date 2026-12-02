#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace hands {
enum Source { Left, Right, Mouse, SourceCount };
struct Point {
    float x = -1, y = -1;
    bool hit() const { return x >= 0 && x <= 1 && y >= 0 && y <= 1; }
};
struct Pointer {
    bool tracked{}, selectActive{}, down{}, changed{}, overButton{}, optical{};
    Point point;
};
using Pointers = std::array<Pointer, SourceCount>;

// A source becoming active with its button already held (or after a tracking
// loss) must first report an open hand. A held action never migrates to another source.
struct PressLatch {
    bool armed{};
    bool press(bool active, bool down, bool changed) {
        if (!active) {
            armed = false;
            return false;
        }
        if (!down) {
            armed = true;
            return false;
        }
        bool rising = armed && changed;
        armed = false;
        return rising;
    }
};

struct Output {
    Point aim, click, uiAim;
    int clickedBy = -1, movedBy = -1, firedBy = -1;
    float moveX{}, moveY{};
    bool gazeClick{};
};

class Controls {
    enum class Gesture { None, Drag, Fire };
    struct Slot {
        PressLatch press;
        Gesture gesture = Gesture::None;
        Point origin, previous;
    };
    std::array<Slot, SourceCount> slots{};
    int hovered = -1;
    bool wasCombat{};

    static bool moved(Point a, Point b) {
        if (!a.hit() || !b.hit())
            return false;
        return std::hypot(a.x - b.x, a.y - b.y) > .012f;
    }

  public:
    Output update(const Pointers &pointers, bool combat, bool stickActive, float stickX, float stickY,
                  Point gaze = {}, bool gripTracked = false) {
        if (wasCombat != combat) {
            slots = {};
            hovered = -1;
            wasCombat = combat;
        }
        Output out;
        bool moving[SourceCount]{};
        for (Source source : {Right, Left, Mouse}) {
            const Pointer &p = pointers[source];
            Slot &slot = slots[source];
            const bool active = p.tracked && p.selectActive;
            const bool pressed = slot.press.press(active, p.down, p.changed);
            moving[source] = moved(p.point, slot.previous);
            if (!p.tracked || !slot.previous.hit() || moving[source] || !p.point.hit())
                slot.previous = p.point;
            const bool leftGripMovement = combat && source == Left && p.optical && gripTracked;
            if (!active || !p.down || !p.point.hit() || leftGripMovement)
                slot.gesture = Gesture::None;
            const bool useGaze = gaze.hit() && (source == Right || (!combat && source == Left));
            const Point target = useGaze ? gaze : p.point;
            if (!pressed || !target.hit() || leftGripMovement)
                continue;
            const bool leftHandMovement = combat && source == Left && p.optical;
            if (!combat || (!leftHandMovement && (useGaze || p.overButton))) {
                // A simultaneous second pinch cannot confirm the next menu.
                if (out.clickedBy < 0) {
                    out.click = target;
                    out.clickedBy = source;
                    out.gazeClick = useGaze;
                }
            } else {
                const bool singlePointerDrag =
                    p.point.x < .48f &&
                    (source == Mouse || (source == Right && !p.optical && !pointers[Left].tracked));
                if (leftHandMovement || (!stickActive && (source == Left || singlePointerDrag))) {
                    slot.gesture = Gesture::Drag;
                    slot.origin = p.point;
                } else if (source != Left)
                    slot.gesture = Gesture::Fire;
            }
        }

        // Use live hands for hover. An idle mouse pose reported by the runtime
        // can coexist with both hands; it takes priority only on deliberate use.
        int preferred = pointers[Right].point.hit() ? Right : pointers[Left].point.hit() ? Left : -1;
        const bool handsTracked = pointers[Left].tracked || pointers[Right].tracked;
        const bool mouseHover = pointers[Mouse].point.hit() && (!handsTracked || moving[Mouse]);
        if (!combat) {
            if (out.clickedBy >= 0)
                hovered = out.clickedBy;
            else if (preferred >= 0) {
                if (hovered < 0 || hovered == Mouse || !pointers[hovered].point.hit())
                    hovered = preferred;
                else {
                    int other = hovered == Right ? Left : Right;
                    if (moving[other] && !moving[hovered])
                        hovered = other;
                }
            } else
                hovered = mouseHover ? Mouse : -1;
            if (hovered >= 0)
                out.aim = pointers[hovered].point;
            if (gaze.hit() && out.clickedBy != Mouse)
                out.aim = gaze;
            return out;
        }

        const bool opticalDrag = pointers[Left].optical && slots[Left].gesture == Gesture::Drag;
        if (stickActive && !opticalDrag) {
            out.moveX = stickX;
            out.moveY = stickY;
        } else
            for (Source s : {Left, Right, Mouse}) {
                if (slots[s].gesture != Gesture::Drag)
                    continue;
                float x = (pointers[s].point.x - slots[s].origin.x) * 8;
                float y = (pointers[s].point.y - slots[s].origin.y) * 8;
                float magnitude = std::max(1.f, std::hypot(x, y));
                out.moveX = x / magnitude;
                out.moveY = y / magnitude;
                out.movedBy = s;
                break;
            }
        for (Source s : {Right, Mouse}) {
            if (slots[s].gesture != Gesture::Fire)
                continue;
            out.firedBy = s;
            out.aim = pointers[s].point;
            break;
        }
        if (out.firedBy < 0) {
            if (pointers[Right].point.hit())
                out.aim = pointers[Right].point;
            else if (mouseHover)
                out.aim = pointers[Mouse].point;
        }
        if (out.clickedBy >= 0)
            out.uiAim = out.click;
        else if (gaze.hit())
            out.uiAim = gaze;
        else if (pointers[Right].overButton)
            out.uiAim = pointers[Right].point;
        else if (preferred < 0 && mouseHover && pointers[Mouse].overButton)
            out.uiAim = pointers[Mouse].point;
        return out;
    }
};
} // namespace hands
