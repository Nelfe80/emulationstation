#pragma once

#include <rapidjson/document.h>
#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

struct ExternalPanelVisual
{
	std::string kind, prefix, value, caption, section, icon, accent, monogram;
	std::vector<std::pair<std::string, std::string>> fields;
	int signal = -1, trend = 0;
	bool verified = false, pending = false, indicator = false;
};

struct ExternalPanelNode
{
	std::string id, type, label, image, description, paging;
	std::vector<std::string> cells;
	ExternalPanelVisual visual;
	std::vector<ExternalPanelNode> children;
	int columns = 3;
	bool enabled = true;
	bool pinned = false;
};

struct ExternalPanelBinding
{
	std::string id, button, gesture, scope, label;
	int holdMs = 600;
	bool operator==(const ExternalPanelBinding& other) const
	{
		return std::tie(id, button, gesture, scope, label, holdMs) ==
			   std::tie(other.id, other.button, other.gesture, other.scope, other.label, other.holdMs);
	}
};

namespace ExternalPanelSchema
{
inline bool idValid(const std::string& id)
{
	return !id.empty() && id.size() <= 80 &&
		   id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
}

inline bool stringValue(const rapidjson::Value& value, std::string& out, size_t limit)
{
	if (!value.IsString() || value.GetStringLength() > limit)
		return false;
	out.assign(value.GetString(), value.GetStringLength());
	return out.find('\0') == std::string::npos;
}

inline bool stringField(const rapidjson::Value& object, const char* key, std::string& out, size_t limit, bool required = false)
{
	if (!object.HasMember(key))
		return !required;
	return stringValue(object[key], out, limit) && (!required || !out.empty());
}

inline bool container(const std::string& type)
{
	return type == "list" || type == "grid" || type == "carousel" || type == "detail" || type == "tabs";
}

inline bool acceptsChild(const std::string& parent, const std::string& type)
{
	if (parent.empty() || parent == "tab" || parent == "row" || parent == "card")
		return container(type);
	if (parent == "tabs")
		return type == "tab";
	if (parent == "list")
		return type == "row" || type == "group";
	if (parent == "group")
		return type == "row";
	if (parent == "grid" || parent == "carousel")
		return type == "card";
	return parent == "detail" && type == "field";
}

// Reject ambiguous duplicates and unsupported fields in this version of the view contract.
inline bool fields(const rapidjson::Value& object, const std::set<std::string>& allowed)
{
	if (!object.IsObject())
		return false;
	std::set<std::string> seen;
	for (auto it = object.MemberBegin(); it != object.MemberEnd(); ++it)
	{
		std::string key(it->name.GetString(), it->name.GetStringLength());
		if (!allowed.count(key) || !seen.insert(key).second)
			return false;
	}
	return true;
}

// Optional, presentation-only metadata. Controls, actions and focus still belong to the row.
inline bool parseVisual(const rapidjson::Value& obj, const std::string& type, ExternalPanelVisual& v)
{
	static const std::set<std::string> common{"kind","prefix","value","caption","section","icon","accent","monogram",
											  "signal","trend","verified","pending","indicator","fields"};
	if (!fields(obj, common) || !stringField(obj,"kind",v.kind,12,true))
		return false;
	const bool list = type=="list";
	const bool row = type=="row";
	const bool card = type=="card";
	const bool supported = ((v.kind=="picker" || v.kind=="options") && list)
		|| (v.kind=="session" && (list || type=="grid"))
		|| ((v.kind=="ranked" || v.kind=="banner" || v.kind=="metrics") && row)
		|| ((v.kind=="identity" || v.kind=="anchor") && (row || card));
	if (!supported) return false;
	if (!stringField(obj,"prefix",v.prefix,160) || !stringField(obj,"value",v.value,512) ||
		!stringField(obj,"caption",v.caption,512) || !stringField(obj,"section",v.section,160) ||
		!stringField(obj,"icon",v.icon,16) || !stringField(obj,"accent",v.accent,6) ||
		!stringField(obj,"monogram",v.monogram,32)) return false;
	if (!v.accent.empty() && (v.accent.size() != 6 || v.accent.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)) return false;
	if (!v.icon.empty() && v.icon != "trophy") return false;
	auto number = [&](const char* key, int& result, int lo, int hi) {
		if (!obj.HasMember(key)) return true;
		if (!obj[key].IsInt()) return false;
		result = obj[key].GetInt();
		return result >= lo && result <= hi;
	};
	auto flag = [&](const char* key, bool& result) {
		if (!obj.HasMember(key)) return true;
		if (!obj[key].IsBool()) return false;
		result = obj[key].GetBool();
		return true;
	};
	if (!number("signal",v.signal,0,4) || !number("trend",v.trend,-1,1) ||
		!flag("verified",v.verified) || !flag("pending",v.pending) || !flag("indicator",v.indicator)) return false;
	if (obj.HasMember("fields"))
	{
		const auto& pairs = obj["fields"];
		if (!pairs.IsArray() || pairs.Size() > 8) return false;
		for (const auto& pair : pairs.GetArray())
		{
			std::string key, value;
			if (!pair.IsArray() || pair.Size() != 2 ||
				!stringValue(pair[0],key,512) || !stringValue(pair[1],value,512)) return false;
			v.fields.emplace_back(std::move(key),std::move(value));
		}
	}
	if (v.kind=="options")
	{
		std::set<std::string> choices;
		for (const auto& pair : v.fields)
			if (pair.first.empty() || pair.second.empty() || !choices.insert(pair.first).second) return false;
		return choices.count(v.value)==1;
	}
	return v.kind != "metrics" || v.fields.size() == 2;
}

inline bool parseNode(const rapidjson::Value& source, const std::string& parent, int depth, std::set<std::string>& ids,
					  ExternalPanelNode& node)
{
	static const std::set<std::string> names{"id",		"type",		"label",  "image",		 "cells", "columns",
											 "enabled", "children", "pinned", "description", "paging", "visual"};
	if (depth > 12 || ids.size() >= 512 || !fields(source, names) || !stringField(source, "id", node.id, 80, true) ||
		!idValid(node.id) || !ids.insert(node.id).second || !stringField(source, "type", node.type, 16, true) ||
		!acceptsChild(parent, node.type) || !stringField(source, "label", node.label, 512) ||
		!stringField(source, "image", node.image, 2048) || !stringField(source, "description", node.description, 2048))
		return false;

	if (source.HasMember("visual") && !parseVisual(source["visual"], node.type, node.visual))
		return false;
	if (source.HasMember("paging") && (node.type != "list" || !stringField(source, "paging", node.paging, 8, true) ||
									   (node.paging != "rows" && node.paging != "groups")))
		return false;
	if (source.HasMember("pinned"))
	{
		if (node.type != "row" || !source["pinned"].IsBool())
			return false;
		node.pinned = source["pinned"].GetBool();
	}
	if ((source.HasMember("image") || source.HasMember("description")) && node.type != "card" && node.type != "row")
		return false;
	if (source.HasMember("enabled"))
	{
		if (!source["enabled"].IsBool() ||
			(node.type != "card" && node.type != "row" && node.type != "group" && node.type != "tab"))
			return false;
		node.enabled = source["enabled"].GetBool();
	}
	if (source.HasMember("columns"))
	{
		const auto& columns = source["columns"];
		if (node.type != "grid" || !columns.IsInt() || columns.GetInt() < 1 || columns.GetInt() > 12)
			return false;
		node.columns = columns.GetInt();
	}
	if (source.HasMember("cells"))
	{
		const auto& cells = source["cells"];
		if ((node.type != "list" && node.type != "field" && node.type != "row" && node.type != "card") || !cells.IsArray() ||
			cells.Size() > 8)
			return false;
		for (const auto& cell : cells.GetArray())
		{
			std::string text;
			if (!stringValue(cell, text, 512))
				return false;
			node.cells.push_back(std::move(text));
		}
	}
	if (source.HasMember("children"))
	{
		const auto& children = source["children"];
		if (!children.IsArray() || children.Size() > 512 - ids.size() ||
			((node.type == "row" || node.type == "card" || node.type == "tab") && children.Size() > 1))
			return false;
		for (const auto& child : children.GetArray())
		{
			node.children.emplace_back();
			if (!parseNode(child, node.type, depth + 1, ids, node.children.back()))
				return false;
		}
	}
	if (node.type == "list")
	{
		int pinned = 0;
		for (const auto& child : node.children)
		{
			if (child.type == "group")
				pinned += static_cast<int>(std::count_if(child.children.begin(), child.children.end(),
														 [](const ExternalPanelNode& row) { return row.pinned; }));
			else if (child.pinned)
				++pinned;
		}
		if (pinned > 1)
			return false;
	}
	return node.type != "tab" || (node.children.size() == 1 && !node.label.empty());
}

inline bool hasId(const ExternalPanelNode& node, const std::string& id, bool requireEnabled = false)
{
	if (requireEnabled && !node.enabled)
		return false;
	if (node.id == id)
		return true;
	for (const auto& child : node.children)
		if (hasId(child, id, requireEnabled))
			return true;
	return false;
}
} // namespace ExternalPanelSchema

inline bool readExternalView(const rapidjson::Value& source, ExternalPanelNode& result)
{
	std::set<std::string> ids;
	ExternalPanelNode candidate;
	if (!ExternalPanelSchema::parseNode(source, "", 1, ids, candidate))
		return false;
	result = std::move(candidate);
	return true;
}

inline bool readExternalActions(const rapidjson::Value& source, std::vector<ExternalPanelBinding>& result)
{
	using namespace ExternalPanelSchema;
	static const std::set<std::string> names{"id", "button", "gesture", "scope", "label", "holdMs"};
	static const std::set<std::string> buttons{"accept", "back", "x",  "y",	 "start", "select", "pageup", "pagedown",
											   "l2",	 "r2",	 "l3", "r3", "up",	  "down",	"left",	  "right"};
	if (!source.IsArray() || source.Size() > 64)
		return false;
	std::set<std::tuple<std::string, std::string, std::string>> combinations;
	std::vector<ExternalPanelBinding> candidate;
	for (const auto& entry : source.GetArray())
	{
		ExternalPanelBinding b;
		if (!fields(entry, names) || !stringField(entry, "id", b.id, 80, true) || !idValid(b.id) ||
			!stringField(entry, "button", b.button, 16, true) || !buttons.count(b.button) ||
			!stringField(entry, "gesture", b.gesture, 8, true) || (b.gesture != "press" && b.gesture != "hold") ||
			!stringField(entry, "label", b.label, 160, true) || !stringField(entry, "scope", b.scope, 80) ||
			(!b.scope.empty() && !idValid(b.scope)) || !combinations.emplace(b.scope, b.button, b.gesture).second)
			return false;
		if (b.scope.empty() && (b.button == "left" || b.button == "right" || b.button == "up" || b.button == "down"))
			return false;
		if (entry.HasMember("holdMs"))
		{
			const auto& ms = entry["holdMs"];
			if (b.gesture != "hold" || !ms.IsInt() || ms.GetInt() < 200 || ms.GetInt() > 3000)
				return false;
			b.holdMs = ms.GetInt();
		}
		candidate.push_back(std::move(b));
	}
	result = std::move(candidate);
	return true;
}

inline bool validExternalViewReferences(const ExternalPanelNode& view, const std::vector<ExternalPanelBinding>& actions,
										const std::string& focusId)
{
	if (!focusId.empty() && !ExternalPanelSchema::hasId(view, focusId, true))
		return false;
	return std::all_of(actions.begin(), actions.end(), [&](const ExternalPanelBinding& b) {
		return b.scope.empty() || ExternalPanelSchema::hasId(view, b.scope);
	});
}

class ExternalPanelInputMap
{
  public:
	using Clock = std::chrono::steady_clock;
	using Emit = std::function<void(const ExternalPanelBinding&, const std::string&)>;
	using Mapped = std::function<bool(const std::string&)>;

	// Root to focused leaf. More specific bindings override the same button and gesture.
	static std::vector<ExternalPanelBinding> applicable(const std::vector<ExternalPanelBinding>& bindings,
														const std::vector<std::string>& focusPath)
	{
		std::vector<ExternalPanelBinding> result;
		auto addScope = [&](const std::string& scope) {
			for (const auto& binding : bindings)
			{
				if (binding.scope != scope)
					continue;
				auto same = std::find_if(result.begin(), result.end(), [&](const ExternalPanelBinding& current) {
					return current.button == binding.button && current.gesture == binding.gesture;
				});
				if (same != result.end())
					*same = binding;
				else
					result.push_back(binding);
			}
		};
		addScope("");
		for (const auto& id : focusPath)
			addScope(id);
		return result;
	}

	bool handle(int device, int type, int id, bool down, const std::vector<ExternalPanelBinding>& bindings,
				const std::vector<std::string>& focusPath, const Mapped& mapped, const Emit& emit,
				Clock::time_point now = Clock::now())
	{
		auto key = std::make_tuple(device, type, id);
		auto previous = mPending.find(key);
		if (previous != mPending.end())
		{
			const auto& active = previous->second;
			const auto& activeButton = active.press.id.empty() ? active.hold.button : active.press.button;
			if (down && mapped(activeButton))
				return true;
			// SDL hats can switch directly between directions without a neutral event.
			auto state = std::move(previous->second);
			mPending.erase(previous);
			// A release can arrive between two UI updates. Classify it using its actual time.
			if (!state.fired)
			{
				if (!state.hold.id.empty() && now >= state.deadline)
					emit(state.hold, state.focus);
				else if (!state.press.id.empty())
					emit(state.press, state.focus);
			}
			if (!down)
				return true;
		}
		if (!down || bindings.empty() || focusPath.empty())
			return false;

		Pending state;
		std::string button;
		for (const auto& b : applicable(bindings, focusPath))
		{
			if ((!button.empty() && button != b.button) || !mapped(b.button))
				continue;
			button = b.button;
			if (b.gesture == "hold")
				state.hold = b;
			else
				state.press = b;
		}
		if (button.empty())
			return false;
		state.focus = focusPath.back();
		state.deadline = now + std::chrono::milliseconds(state.hold.holdMs);
		state.fired = state.hold.id.empty();
		mPending.emplace(key, state);
		if (state.fired)
			emit(state.press, state.focus);
		return true;
	}

	void update(const Emit& emit, Clock::time_point now = Clock::now())
	{
		for (auto& pending : mPending)
		{
			auto& state = pending.second;
			if (!state.fired && now >= state.deadline)
			{
				state.fired = true;
				emit(state.hold, state.focus);
			}
		}
	}

	void cancel()
	{
		mPending.clear();
	}

  private:
	struct Pending
	{
		ExternalPanelBinding press, hold;
		std::string focus;
		Clock::time_point deadline;
		bool fired = false;
	};
	std::map<std::tuple<int, int, int>, Pending> mPending;
};
