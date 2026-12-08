// Compile with RapidJSON and the es-app/src include directory.
#include "services/ExternalLaunchSession.h"
#include <cassert>

int main()
{
	const std::string id = "1234567890abcdef1234567890abcdef";
	const std::string fields = R"("epoch":"42","system":"snes","path":"D:\\roms\\snes\\Partie.zip")";
	const std::string prefix = "{\"sessionId\":\"" + id + "\",";
	ExternalLaunchSession session;
	auto accepted = [&](const std::string& body) { return ExternalLaunchSession::parse(body, session); };
	assert(accepted(prefix + fields + "}"));
	assert(session.id == id && session.epoch == "42");
	assert(session.matchesSelection({"gamelist", "favorites", "favorites", "snes", "D:/roms/snes/Partie.zip"}));
	assert(!session.matchesSelection({"gamelist", "snes", "", "nes", "D:/roms/snes/Partie.zip"}));
	assert(!session.matchesSelection({"gamelist", "snes", "", "snes", "D:/roms/snes/Autre.zip"}));
	assert(!session.matchesSelection({"systems", "snes", "", "", ""}));
	assert(!session.matchesSelection({}));
	assert(!accepted("{\"sessionId\":\"A" + id.substr(1) + "\"," + fields + "}"));
	assert(!accepted("{\"sessionId\":\"..\"," + fields + "}"));
	assert(!accepted(prefix + fields + ",\"core\":\"snes9x\"}"));
	assert(!accepted(prefix + fields + ",\"epoch\":\"42\"}"));
	assert(!accepted(prefix + "\"epoch\":42,\"system\":\"snes\",\"path\":\"rom\"}"));
	assert(!accepted(prefix + "\"epoch\":\"42\",\"path\":\"rom\"}"));
	assert(!accepted(prefix + "\"epoch\":\"\",\"system\":\"snes\",\"path\":\"rom\"}"));
	assert(!accepted(prefix + "\"epoch\":\"42\",\"system\":\"snes\",\"path\":\"rom\\u0000\"}"));
	assert(!accepted(prefix + fields + "}" + std::string(1, '\0') + "x"));
	assert(!accepted(std::string(16385, ' ')));
	assert(!accepted("[]"));
}
