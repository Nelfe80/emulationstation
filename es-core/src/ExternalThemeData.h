#pragma once

#include <cstdint>
#include <map>
#include <string>

// Components opt in with direct <text> or <visible> bindings, e.g.
// {external:room.players}. Data from the client is always treated as a value.
namespace ExternalThemeData
{
	struct Value
	{
		std::string text;
		bool visible = false;
	};
	using Values = std::map<std::string, Value>;

	bool validKey(const std::string& key);
	std::string bindingKey(const std::string& expression);
	Value get(const std::string& key);
	void invalidate();

	void replace(const Values& values, uint64_t selectionSequence);
	void clear();
	bool hasSelectionValues();
	void clearSelection();
	bool needsRefresh();
}
