#pragma once

#include "ExternalThemeData.h"
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <utility>

struct ExternalThemeDataRequest
{
	ExternalThemeData::Values values;
	uint64_t selectionSequence = 0;
};

inline bool readExternalThemeData(const std::string& body, ExternalThemeDataRequest& output)
{
	if (body.size() > 65536 || body.find('\0') != std::string::npos)
		return false;
	rapidjson::Document doc;
	if (doc.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body.c_str()).HasParseError() ||
		!doc.IsObject() || !doc.HasMember("values") || !doc["values"].IsObject() || doc["values"].MemberCount() > 128)
		return false;

	ExternalThemeDataRequest parsed;
	if (doc.HasMember("selectionSequence"))
	{
		const auto& sequence = doc["selectionSequence"];
		if (!sequence.IsUint64() || sequence.GetUint64() == 0)
			return false;
		parsed.selectionSequence = sequence.GetUint64();
	}
	if (doc.MemberCount() != (parsed.selectionSequence ? 2u : 1u))
		return false;

	for (auto member = doc["values"].MemberBegin(); member != doc["values"].MemberEnd(); ++member)
	{
		std::string key(member->name.GetString(), member->name.GetStringLength());
		if (!ExternalThemeData::validKey(key))
			return false;
		const auto& input = member->value;
		ExternalThemeData::Value value;
		if (input.IsString())
		{
			if (input.GetStringLength() > 1024)
				return false;
			value.text.assign(input.GetString(), input.GetStringLength());
			if (value.text.find('\0') != std::string::npos)
				return false;
			value.visible = !value.text.empty();
		}
		else if (input.IsBool() || input.IsNumber())
		{
			rapidjson::StringBuffer buffer;
			rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
			if (!input.Accept(writer))
				return false;
			value.text.assign(buffer.GetString(), buffer.GetSize());
			value.visible = input.IsBool() ? input.GetBool() : input.GetDouble() != 0;
		}
		else
			return false;
		if (!parsed.values.emplace(std::move(key), std::move(value)).second)
			return false;
	}
	output = std::move(parsed);
	return true;
}
