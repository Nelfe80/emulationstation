#include "ExternalFrontendEventJournal.h"
#include <cassert>
#include <iostream>
#include <thread>

int main()
{
	using Scripting::ExternalFrontendEventJournal;
	ExternalFrontendEventJournal journal("epoch-1");
	auto first = journal.read(0, "");
	assert(first.reset && first.latest == 0 && first.events.empty());
	assert(journal.publish("frontend-selection", { "gamelist", "favorites", "favorites", "nes", "a.nes" }) == 1);
	assert(journal.publish("game-launching", { "1" }) == 2);
	assert(journal.publish("game-process-starting", { "1" }) == 3);
	assert(journal.publish("game-process-exited", { "1" }) == 4);
	assert(journal.publish("frontend-restored", { "1" }) == 5);
	assert(journal.publish("frontend-ready", {}) == 6);

	auto reconnect = journal.read(0, "");
	assert(reconnect.reset && reconnect.latest == 6 && reconnect.events.empty());
	assert(reconnect.selection.sequence == 1 && reconnect.lifecycle.sequence == 5 && reconnect.availability.sequence == 6);
	auto incremental = journal.read(2, "epoch-1");
	assert(!incremental.reset && incremental.events.size() == 4);
	assert(incremental.events.front().sequence == 3 && incremental.events.back().sequence == 6);
	assert(journal.read(6, "epoch-1").events.empty());
	assert(journal.read(7, "epoch-1").reset);
	assert(journal.read(6, "old-epoch").reset);
	for (int i = 0; i < 600; ++i) journal.publish("panel-action", { "test" });
	auto overflow = journal.read(6, "epoch-1");
	assert(overflow.reset && overflow.events.empty() && overflow.selection.sequence == 1);
	auto tail = journal.read(94, "epoch-1");
	assert(!tail.reset && tail.events.size() == 512 && tail.events.front().sequence == 95 && tail.events.back().sequence == 606);

	auto menu = journal.publish("game-options-opened", { "nes", "a.nes", "1" });
	assert(journal.read(0, "").gameMenu.sequence == menu);
	auto replacement = journal.publish("game-options-opened", { "snes", "b.sfc", "2" });
	journal.publish("game-options-closed", { std::to_string(menu) });
	assert(journal.read(0, "").gameMenu.sequence == replacement);
	journal.publish("game-options-closed", { std::to_string(replacement) });
	assert(journal.read(0, "").gameMenu.sequence == 0);

	ExternalFrontendEventJournal concurrent("epoch-2");
	std::thread writers[4];
	for (auto& writer : writers) writer = std::thread([&] {
		for (int i = 0; i < 100; ++i) concurrent.publish("test", {});
	});
	for (auto& writer : writers) writer.join();
	auto result = concurrent.read(0, "epoch-2");
	assert(!result.reset && result.latest == 400 && result.events.size() == 400);
	for (uint64_t i = 0; i < 400; ++i) assert(result.events[i].sequence == i + 1);
	std::cout << "event journal checks passed\n";
}
