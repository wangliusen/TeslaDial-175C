#pragma once
#include <cstdint>
namespace dial::screen70 {
// Renderer only. Commands are serialized after the previous DMA completes.
// Periodic reassertion does not reset the panel or change the selected light.
struct PanelPolicy {
    int64_t keepAt=0, refreshAt=0, retryAt=0;
    bool driving=false, requested=false, fault=false;
    enum class Action { None, Keep, Refresh };
    Action tick(int64_t now,bool guard,bool awake,bool wake) {
        if (!awake) {
            driving=requested=false; keepAt=refreshAt=retryAt=0;
            return Action::None;
        }
        const bool entering=guard && !driving;
        driving=guard;
        const bool refresh = requested || wake || entering ||
            (fault && now>=retryAt) || (guard && now>=refreshAt);
        if (!refresh && (!guard || now<keepAt)) return Action::None;
        requested=false;
        keepAt=now+3000;
        if (refresh) refreshAt=now+12000;
        return refresh?Action::Refresh:Action::Keep;
    }
    void failed(int64_t now) {fault=true;retryAt=now+500;}
};
} // namespace dial::screen70
