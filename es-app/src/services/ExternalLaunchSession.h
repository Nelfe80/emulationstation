#pragma once

#include "guis/ExternalPanelView.h"

struct ExternalLaunchSession
{
	std::string id, epoch, system, path;

	bool matchesSelection(const std::vector<std::string>& selection) const
	{
		if (selection.size() != 5 || selection[0] != "gamelist" || system != selection[3]) return false;
		std::string canonical(path);
		std::replace(canonical.begin(), canonical.end(), '\\', '/');
		return canonical == selection[4];
	}

	static bool parse(const std::string& body, ExternalLaunchSession& session)
	{
		using namespace ExternalPanelSchema;
		rapidjson::Document doc;
		return body.size() <= 16384 && body.find('\0') == std::string::npos &&
			!doc.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body.c_str()).HasParseError() &&
			fields(doc, { "sessionId", "epoch", "system", "path" }) &&
			stringField(doc, "sessionId", session.id, 32, true) && session.id.size() == 32 &&
			session.id.find_first_not_of("0123456789abcdef") == std::string::npos &&
			stringField(doc, "epoch", session.epoch, 80, true) &&
			stringField(doc, "system", session.system, 160, true) && stringField(doc, "path", session.path, 8192, true);
	}
};
