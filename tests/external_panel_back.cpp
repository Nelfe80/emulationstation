// Build with a C++14 compiler and RapidJSON 1.1 headers, like external_panel_view.cpp.
#include "../es-app/src/guis/ExternalPanelView.h"
#include <cassert>

int main()
{
    ExternalPanelInputMap map;
    using Clock = ExternalPanelInputMap::Clock;
    const auto epoch = Clock::time_point{};
    const std::vector<std::string> path{"root", "row"};
    const std::vector<ExternalPanelBinding> bindings{
        {"dismiss", "back", "press", "root", "Close", 600},
    };
    std::vector<std::pair<std::string, std::string>> events;
    auto emit = [&](const ExternalPanelBinding& b, const std::string& focus) {
        assert(b.gesture == "press");
        events.emplace_back(b.id, focus);
    };
    auto input = [&](int key, const std::string& button, bool down, int ms) {
        return map.handle(0, 1, key, down, bindings, path,
            [&](const std::string& b) { return b == button; }, emit,
            epoch + std::chrono::milliseconds(ms));
    };
    auto tick = [&](int ms) { map.update(emit, epoch + std::chrono::milliseconds(ms)); };

    // No action or loss of the binding after 50 s without controller input.
    tick(50000);
    assert(events.empty());
    assert(input(7, "back", true, 50001));
    assert(events.size() == 1 && events[0] == std::make_pair(std::string("dismiss"), std::string("row")));
    assert(input(7, "", false, 50080));
    assert(events.size() == 1);

    // Holding the same Back mapping still emits just one press, including repeats and release.
    assert(input(7, "back", true, 51000));
    assert(input(7, "back", true, 51100));
    tick(53000);
    assert(input(7, "", false, 53100));
    assert(events.size() == 2 && events[1] == events[0]);

    // An unbound shoulder button must not produce the retired second action.
    assert(!input(8, "pagedown", true, 54000));
    tick(56000);
    assert(!input(8, "", false, 56100));
    assert(events.size() == 2);
}
