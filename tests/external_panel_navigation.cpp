// Link with es-app/src/guis/ExternalPanelNavigation.cpp, using RapidJSON headers.
#include "../es-app/src/guis/ExternalPanelNavigation.h"
#include <cassert>

struct NavigationProbe : ExternalPanelNavigation
{
	using ExternalPanelNavigation::visibleTabs;
	std::vector<std::string> visibleIds(int capacity) const
	{
		std::vector<std::string> ids;
		for (int index : visibleRows(capacity))
			ids.push_back(mRows[index].node->id);
		return ids;
	}
};

int main()
{
	using Range = std::pair<size_t, size_t>;
	const std::vector<float> widths{30, 50, 40, 20, 70};
	assert(NavigationProbe::visibleTabs(widths, 0, 74) == Range(0, 1)); // No fragment of the second label.
	assert(NavigationProbe::visibleTabs(widths, 2, 110) == Range(1, 4)); // Both full neighbors.
	assert(NavigationProbe::visibleTabs(widths, 4, 105) == Range(3, 5)); // The last selected tab stays visible.
	assert(NavigationProbe::visibleTabs({100, 30}, 0, 100) == Range(0, 1)); // A long translated label fills the rail.
	assert(NavigationProbe::visibleTabs(widths, 0, 210) == Range(0, 5));
	const char* json = R"({"id":"root","type":"tabs","children":[
		{"id":"score","type":"tab","label":"Scores","children":[{"id":"list","type":"list","children":[
			{"id":"today","type":"group","children":[{"id":"a","type":"row"},{"id":"unavailable","type":"row","enabled":false}]},
			{"id":"alltime","type":"group","children":[{"id":"b","type":"row","children":[
				{"id":"ghost","type":"carousel","children":[{"id":"local","type":"card"},{"id":"shared","type":"card"}]}]}]}
		]}]},
		{"id":"off","type":"tab","label":"Hidden","enabled":false,"children":[{"id":"empty","type":"list"}]},
		{"id":"deck","type":"tab","label":"Players","children":[{"id":"grid","type":"grid","columns":3,"children":[
			{"id":"p1","type":"card"},{"id":"p2","type":"card"},{"id":"p3","type":"card"},
			{"id":"p4","type":"card","enabled":false},{"id":"p5","type":"card"}]}]}
	]})";
	rapidjson::Document doc;
	ExternalPanelNode view;
	assert(!doc.Parse(json).HasParseError() && readExternalView(doc, view));
	NavigationProbe nav;
	std::string action;
	auto current = [&]() { return nav.focusPath().back(); };
	nav.replace(view, "");
	assert(current() == "a");
	assert(nav.move(0, 1) && current() == "b"); // Skip group headings and disabled rows.
	assert(nav.activate(action) && action.empty() && current() == "local");
	assert(nav.nested() && !nav.canYieldToMenu());
	assert(nav.move(1, 0) && current() == "shared");
	assert(!nav.move(1, 0));
	assert(nav.activate(action) && action == "shared");
	nav.replace(view, "");
	assert(current() == "shared"); // Full update inside a nested selector.
	assert(nav.back() && current() == "b" && !nav.nested() && nav.canYieldToMenu());
	assert(!nav.back());
	assert(nav.page(1) && current() == "p1"); // Skip disabled tab.
	assert(!nav.move(-1, 0));				  // At dock-facing edge with a menu alongside.
	assert(nav.move(1, 0) && current() == "p2");
	assert(nav.move(1, 0) && current() == "p3");
	assert(!nav.move(1, 0));					 // Keep horizontal input from wrapping to row 2.
	assert(nav.move(0, 1) && current() == "p5"); // Short final row.
	assert(!nav.move(-1, 0));					 // Disabled p4.
	assert(nav.move(0, -1) && current() == "p2");
	assert(nav.move(0, -1) && current() == "deck"); // Enter tab strip at grid top.
	assert(nav.move(-1, 0) && current() == "score");
	assert(nav.activate(action) && action.empty() && current() == "b");

	// Atomic redraw with reordered rows keeps ids. A removed focused row falls back.
	auto& group1 = view.children[0].children[0].children[0].children;
	auto& group2 = view.children[0].children[0].children[1].children;
	group1.emplace_back(group2.front());
	group2.clear();
	nav.replace(view, "");
	assert(current() == "b" && nav.focusPath()[3] == "today");
	nav.replace(view, "shared");
	assert(current() == "shared" && nav.nested());
	group1.pop_back();
	nav.replace(view, "");
	assert(current() == "a" && !nav.nested());

	// A now-empty tab strip remains usable after the last child is removed.
	view.children.clear();
	nav.replace(view, "");
	assert(current() == "root");
	assert(!nav.activate(action) && !nav.page(1));

	ExternalPanelNode scores;
	assert(!doc.Parse(R"({"id":"scores","type":"list","children":[
		{"id":"one","type":"row"},{"id":"two","type":"row"},
		{"id":"three","type":"row"},{"id":"four","type":"row","pinned":true}]})")
				.HasParseError());
	assert(readExternalView(doc, scores));
	nav.replace(scores, "two");
	assert((nav.visibleIds(3) == std::vector<std::string>{"one", "two", "four"}));
	nav.replace(scores, "four");
	assert((nav.visibleIds(3) == std::vector<std::string>{"two", "three", "four"}));
	scores.children[3].pinned = false;
	scores.children[0].pinned = true;
	nav.replace(scores, "");
	assert((nav.visibleIds(3) == std::vector<std::string>{"three", "four", "one"}));
	assert((nav.visibleIds(1) == std::vector<std::string>{"four"}));

	// Page within the active list without involving the client or changing tabs.
	ExternalPanelNode leaderboard;
	assert(!doc.Parse(R"({"id":"rank","type":"list","paging":"rows","children":[
		{"id":"g1","type":"group","children":[{"id":"r1","type":"row"},{"id":"r2","type":"row"}]},
		{"id":"g2","type":"group","enabled":false,"children":[{"id":"rx","type":"row"}]},
		{"id":"g3","type":"group","children":[{"id":"r3","type":"row"},{"id":"r4","type":"row"},{"id":"r5","type":"row"},
		    {"id":"ignored","type":"row","enabled":false},{"id":"r6","type":"row"},{"id":"r7","type":"row"}]}]})")
				.HasParseError());
	assert(readExternalView(doc, leaderboard));
	nav.replace(leaderboard, "r1");
	assert(nav.page(1) && current() == "r6");
	assert(nav.page(1) && current() == "r7");
	assert(!nav.page(1));
	assert(nav.page(-1) && current() == "r2"); // Counts selectable rows only.
	assert(nav.page(-1) && current() == "r1");
	leaderboard.paging = "groups";
	nav.replace(leaderboard, "r2");
	assert(nav.page(1) && current() == "r3");
	nav.replace(leaderboard, "r7");
	assert(nav.page(-1) && current() == "r1");
	assert(!nav.page(-1));
}
