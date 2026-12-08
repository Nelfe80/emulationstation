// Build with a C++14 compiler and RapidJSON 1.1 headers.
#include "../es-app/src/guis/ExternalPanelView.h"
#include <cassert>

namespace
{
bool parseView(const char* json, ExternalPanelNode& out)
{
	rapidjson::Document doc;
	return !doc.Parse(json).HasParseError() && readExternalView(doc, out);
}

bool parseActions(const char* json, std::vector<ExternalPanelBinding>& out)
{
	rapidjson::Document doc;
	return !doc.Parse(json).HasParseError() && readExternalActions(doc, out);
}
} // namespace

int main()
{
	ExternalPanelNode tree;
	assert(parseView(R"({"id":"panel","type":"tabs","children":[
		{"id":"rank","type":"tab","label":"Rankings","children":[
			{"id":"scores","type":"list","cells":["Player","Score"],"children":[
				{"id":"today","type":"group","label":"Today","children":[
					{"id":"entry.7","type":"row","pinned":true,"description":"Beat the world record before the timer ends.","cells":["Player 7","5230"],"children":[
						{"id":"detail.7","type":"detail","children":[{"id":"score.7","type":"field","label":"Best","cells":["5230"]}]}
					]}
				]}
			]}
		]},
		{"id":"players","type":"tab","label":"Players","children":[
			{"id":"cards","type":"grid","columns":3,"children":[{"id":"new","type":"card","label":"New player","enabled":false}]}
		]}
	]})",
					 tree));
	assert(!parseView(R"({"id":"replacement","type":"list","children":[{"id":"replacement","type":"row"}]})", tree));
	assert(!parseView(R"({"id":"replacement","type":"grid","columns":13})", tree));
	assert(!parseView(R"({"id":"replacement","type":"list","children":[{"id":"x","type":"tab"}]})", tree));
	assert(
		!parseView(R"({"id":"replacement","type":"tabs","children":[{"id":"empty","type":"tab","label":"Empty tab"}]})", tree));
	assert(!parseView(R"({"id":"replacement","type":"list","children":[{"id":"row","type":"row","image":"one","image":"two"}]})",
					  tree));
	assert(!parseView(R"({"id":"bad\u0000id","type":"list"})", tree));
	assert(!parseView(R"({"id":"lots","type":"list","children":[{"id":"a","type":"row","pinned":true},
		{"id":"g","type":"group","children":[{"id":"b","type":"row","pinned":true}]}]})",
					  tree));
	assert(tree.id == "panel" && tree.children.size() == 2);
	const auto& record = tree.children[0].children[0].children[0].children[0];
	assert(record.pinned && !record.description.empty());

	ExternalPanelNode decorated;
	assert(parseView(R"({"id":"scores","type":"list","children":[
		{"id":"winner","type":"row","label":"Ada","visual":{"kind":"ranked","prefix":"#1","section":"Podium","value":"674,320","icon":"trophy","verified":true,"trend":1}},
		{"id":"room","type":"row","visual":{"kind":"metrics","indicator":true,"fields":[["Inscrits","18"],["En ligne","4"]]}},
		{"id":"inv","type":"row","visual":{"kind":"identity","monogram":"A","accent":"1177cc","signal":3,"value":"72 ms"}}]})", decorated));
	assert(decorated.children[0].visual.verified && decorated.children[0].visual.trend == 1);
	assert(decorated.children[1].visual.fields[1].second == "4");
	assert(decorated.children[2].visual.signal == 3 && decorated.children[2].visual.value == "72 ms");
	assert(parseView(R"({"id":"p","type":"list","visual":{"kind":"picker","caption":"Fantômes","fields":[["Étape","01:42"]]}})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","visual":{"kind":"ranked"}})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","children":[{"id":"r","type":"row","visual":{"kind":"identity","signal":5}}]})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","children":[{"id":"r","type":"row","visual":{"kind":"identity","accent":"#0088ff"}}]})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","children":[{"id":"r","type":"row","visual":{"kind":"metrics","fields":[["Inscrits","18"]]}}]})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","visual":{"kind":"picker","kind":"picker"}})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","visual":{"kind":"picker","command":"play"}})", decorated));
	assert(decorated.visual.kind == "picker" && decorated.visual.fields.size() == 1);
	assert(parseView(R"({"id":"p","type":"list","visual":{"kind":"options","value":"1","fields":[["0","Global"],["1","Any%"]]}})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","visual":{"kind":"options","value":"2","fields":[["1","Any%"]]}})", decorated));
	assert(!parseView(R"({"id":"p","type":"list","visual":{"kind":"options","value":"1","fields":[["1","Any%"],["1","All"]]}})", decorated));
	assert(parseView(R"({"id":"p","type":"grid","visual":{"kind":"session"}})", decorated));

	std::vector<ExternalPanelBinding> actions;
	assert(parseActions(R"([
		{"id":"open","button":"y","gesture":"press","label":"Open"},
		{"id":"launch","button":"y","gesture":"press","scope":"rank","label":"Launch"},
		{"id":"ready","button":"y","gesture":"hold","scope":"entry.7","label":"Ready","holdMs":800},
		{"id":"more","button":"x","gesture":"press","scope":"scores","label":"Details"}
	])",
						actions));
	assert(!parseActions(R"([{"id":"no","button":"quit","gesture":"press","label":"Back"}])", actions));
	assert(!parseActions(R"([{"id":"no","button":"x","gesture":"hold","holdMs":0,"label":"Run"}])", actions));
	assert(!parseActions(
		R"([{"id":"a","button":"y","gesture":"press","label":"A"},{"id":"b","button":"y","gesture":"press","label":"B"}])",
		actions));
	assert(!parseActions(R"([{"id":"no","button":"left","gesture":"press","label":"Adjust"}])", actions));
	assert(actions.size() == 4);
	assert(validExternalViewReferences(tree, actions, "entry.7"));
	assert(!validExternalViewReferences(tree, actions, "unknown"));
	assert(!validExternalViewReferences(tree, actions, "new"));
	auto bad = actions;
	bad.front().scope = "unknown";
	assert(!validExternalViewReferences(tree, bad, ""));

	ExternalPanelInputMap map;
	using Clock = ExternalPanelInputMap::Clock;
	const auto epoch = Clock::time_point{};
	std::vector<std::string> path{"panel", "rank", "scores", "today", "entry.7"};
	std::vector<std::pair<std::string, std::string>> events;
	auto emit = [&](const ExternalPanelBinding& b, const std::string& focus) { events.emplace_back(b.id, focus); };
	auto input = [&](int device, int key, const std::string& button, bool down, int time) {
		return map.handle(
			device, 1, key, down, actions, path, [&](const std::string& b) { return b == button; }, emit,
			epoch + std::chrono::milliseconds(time));
	};
	auto tick = [&](int ms) { map.update(emit, epoch + std::chrono::milliseconds(ms)); };

	// Scope specificity, short release, repeats and two controllers using the same physical id.
	assert(input(0, 3, "y", true, 0));
	assert(input(0, 3, "y", true, 10));
	assert(input(1, 3, "y", true, 20));
	assert(events.empty());
	assert(input(1, 3, "", false, 300));
	assert(events.size() == 1 && events[0].first == "launch" && events[0].second == "entry.7");
	tick(799);
	assert(events.size() == 1);
	tick(800);
	tick(900);
	assert(input(0, 3, "", false, 950));
	assert(events.size() == 2 && events.back().first == "ready");

	// Release occurs before the next frame, but the threshold was reached.
	assert(input(0, 3, "y", true, 1000));
	assert(input(0, 3, "", false, 1800));
	assert(events.size() == 3 && events.back().first == "ready");
	assert(input(0, 3, "y", true, 2000));
	map.cancel();
	tick(3000);
	assert(!input(0, 3, "", false, 3200));
	assert(events.size() == 3);
	assert(input(0, 2, "x", true, 3300) && input(0, 2, "x", true, 3310));
	assert(events.size() == 4 && events.back().first == "more");
	assert(input(0, 2, "", false, 3330));
	path = {"panel", "players", "cards", "new"};
	assert(!input(0, 2, "x", true, 3500));
	assert(input(0, 3, "y", true, 3600));
	assert(events.size() == 5 && events.back().first == "open");
	assert(events.back().second == "new");

	// Generic legacy client: the same Back input can still be bound to two different operations.
	assert(parseActions(R"([
		{"id":"unready","button":"back","gesture":"press","scope":"players","label":"Unready"},
		{"id":"leave","button":"back","gesture":"hold","scope":"players","label":"Leave","holdMs":500}
	])",
						actions));
	assert(input(0, 7, "back", true, 4000));
	assert(input(0, 7, "", false, 4100));
	assert(events.back().first == "unready");
	assert(input(0, 7, "back", true, 4200));
	tick(4700);
	assert(events.back().first == "leave");
	const auto count = events.size();
	assert(input(0, 7, "", false, 4800) && events.size() == count);

	assert(parseActions(R"([
		{"id":"opacity-down","button":"left","gesture":"press","scope":"entry.7","label":"Less opacity"},
		{"id":"opacity-up","button":"right","gesture":"press","scope":"entry.7","label":"More opacity"}
	])",
						actions));
	assert(!input(0, 9, "right", true, 4900));
	path = {"panel", "rank", "scores", "today", "entry.7"};
	assert(input(0, 9, "right", true, 5000) && events.back().first == "opacity-up");
	assert(input(0, 9, "", false, 5010));
	assert(input(0, 8, "left", true, 5100) && events.back().first == "opacity-down");
	// A physical D-pad hat may switch directions without reporting a centred position.
	assert(input(0, 8, "right", true, 5200) && events.back().first == "opacity-up");
	assert(input(0, 8, "", false, 5300));
}
