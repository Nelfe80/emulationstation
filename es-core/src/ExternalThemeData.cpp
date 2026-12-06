#include "ExternalThemeData.h"
#include "Scripting.h"

#include <atomic>

namespace
{
	// Only the UI thread reads or changes the snapshots. Theme loading can
	// invalidate them from another thread without touching a component.
	ExternalThemeData::Values globalValues;
	ExternalThemeData::Values selectionValues;
	std::atomic<bool> dirty{false};
}

ExternalThemeData::Value ExternalThemeData::get(const std::string& key)
{
	auto item = selectionValues.find(key);
	if (item != selectionValues.end())
		return item->second;
	item = globalValues.find(key);
	return item == globalValues.end() ? Value() : item->second;
}

bool ExternalThemeData::validKey(const std::string& key)
{
	return !key.empty() && key.size() <= 80 &&
		key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
}

std::string ExternalThemeData::bindingKey(const std::string& expression)
{
	const std::string prefix = "{external:";
	if (expression.size() < prefix.size() + 2 || expression.compare(0, prefix.size(), prefix) != 0 || expression.back() != '}')
		return {};
	auto key = expression.substr(prefix.size(), expression.size() - prefix.size() - 1);
	return validKey(key) ? key : std::string();
}

void ExternalThemeData::invalidate()
{
	dirty = true;
}

void ExternalThemeData::replace(const Values& values, uint64_t selectionSequence)
{
	(selectionSequence ? selectionValues : globalValues) = values;
	dirty = true;
}

bool ExternalThemeData::hasSelectionValues()
{
	return !selectionValues.empty();
}

void ExternalThemeData::clearSelection()
{
	if (!selectionValues.empty())
	{
		selectionValues.clear();
		dirty = true;
	}
}

void ExternalThemeData::clear()
{
	clearSelection();
	if (!globalValues.empty())
	{
		globalValues.clear();
		dirty = true;
	}
}

bool ExternalThemeData::needsRefresh()
{
	if ((!globalValues.empty() || !selectionValues.empty()) && !Scripting::externalApiEnabled())
		clear();
	return dirty.exchange(false);
}
