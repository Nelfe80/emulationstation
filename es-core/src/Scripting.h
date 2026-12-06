#pragma once
#ifndef ES_CORE_SCRIPTING_H
#define ES_CORE_SCRIPTING_H

#include <string>
#include <cstdint>
#include <vector>

namespace Scripting
{
	struct Event
	{
		uint64_t sequence = 0;
		std::string name;
		std::vector<std::string> arguments;
	};

	struct EventSnapshot
	{
		std::string epoch;
		uint64_t latest;
		bool reset;
		std::vector<Event> events;
		Event selection;
		Event lifecycle;
		Event availability;
		Event gameMenu;
	};

	void setExternalApiEnabled(bool enabled);
	bool externalApiEnabled();
	uint64_t publishEvent(const std::string& name, const std::vector<std::string>& arguments = {}) noexcept;
	EventSnapshot getEvents(uint64_t after, const std::string& epoch);

	void fireEvent(const std::string& eventName, const std::string& arg1="", const std::string& arg2="", const std::string& arg3="");
	void exitScriptingEngine();
} // Scripting::

#endif //ES_CORE_SCRIPTING_H
