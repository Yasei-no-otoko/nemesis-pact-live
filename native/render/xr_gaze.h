#pragma once
#include <openxr/openxr.h>

struct XrGaze {
    bool supported{};
    bool enabled{};
    XrActionSet set{};
    XrAction action{};
    XrSpace space{};

    void bind(XrInstance instance, XrSession session);
    XrResult attach(XrSession session, XrActionSet pilot);
    XrResult sync(XrSession session, XrActionSet pilot, bool hasUi) const;
    void release();
    bool target(XrSession session, XrSpace local, XrTime time, XrPosef table, float &u, float &v) const;
};
