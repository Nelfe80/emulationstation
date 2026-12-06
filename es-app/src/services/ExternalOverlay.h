#pragma once

#include "guis/ExternalPresentation.h"
#include <cstdint>

struct ExternalOverlayDefinition
{
	std::string id;
	ExternalPresentationLayout layout;
	int leaseSeconds = 120;
};

struct ExternalOverlayPatch
{
	bool keepalive = false;
	ExternalPresentationLayout layout;
};

namespace ExternalOverlay
{
	bool parseDefinition(const std::string& body, ExternalOverlayDefinition& definition);
	bool parsePatch(const std::string& body, ExternalOverlayPatch& patch);
	std::string open(Window* window, const ExternalOverlayDefinition& definition);
	std::string patch(Window* window, const std::string& id, uint64_t instance, const ExternalOverlayPatch& patch);
	std::string close(Window* window, const std::string& id, uint64_t instance);
	void render(Window* window);
	void clear(Window* window);
	int idleTimeout(Window* window, int timeout);
}
