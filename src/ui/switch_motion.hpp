// A switch that turns (the menu's and the friends list's): its row is made again in its new state, so the way there is
// played after: the knob slides from the other end, the green comes or goes.
#pragma once

#include <RmlUi/Core.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>

namespace ui {

class SwitchMotion {
public:
    // The page shown now: another one's switches are as they are.
    void page(const std::string& name) {
        if (name != page_) page_ = name, seen_.clear();
    }

    // The switch in `row`, just made; laid out already. A row made again on the way goes on from where it was.
    void shown(Rml::Element* row, const std::string& key, bool on) {
        const auto now = Clock::now();
        const auto [it, fresh] = seen_.try_emplace(key, One{on, {}});
        if (!fresh && it->second.on != on) it->second = {on, now};
        const float gone = std::chrono::duration<float>(now - it->second.turned).count();
        Rml::Element *sw = row ? row->QuerySelector(".switch") : nullptr, *knob = sw ? sw->QuerySelector(".knob") : nullptr;
        if (!knob || gone >= kTime) return;
        const float rest = 1 - gone / kTime, left = rest * rest * rest; // (the way still to go: cubic, out)
        const float way = sw->GetBox().GetSize().x - knob->GetBox().GetSize(Rml::BoxArea::Margin).x;
        const Rml::Tween ease(Rml::Tween::Cubic, Rml::Tween::Out);
        const Rml::Property from((on ? -way : way) * left, Rml::Unit::PX);
        knob->Animate("left", Rml::Property(0.0f, Rml::Unit::PX), kTime - gone, ease, 1, false, 0, &from);
        if (Rml::Element* lit = sw->QuerySelector(on ? ".unlit" : ".lit")) {
            const Rml::Property full(left, Rml::Unit::NUMBER);
            lit->Animate("opacity", Rml::Property(0.0f, Rml::Unit::NUMBER), kTime - gone, ease, 1, false, 0, &full);
        }
    }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr float kTime = 0.2f; // s
    struct One {
        bool on;
        Clock::time_point turned;
    };
    std::string page_;
    std::map<std::string, One> seen_;
};

} // namespace ui
