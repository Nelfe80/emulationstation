#pragma once

#include <cstdint>
#include <memory>
#include <string>

class Window;
struct ExternalPanelDefinition;

struct ExternalNavigationRequest
{
	std::string view, system, path, collection;
	std::string sourcePanel;
	uint64_t sourceInstance = 0;
	bool openGameMenu = false;
	std::shared_ptr<const ExternalPanelDefinition> panel;
};

// All operations run on the frontend thread. HTTP 202 acknowledges enqueueing;
// the terminal command-result is sent after the requested view has been drawn.
namespace ExternalNavigation
{
	void start(Window* window, const std::string& requestId, const ExternalNavigationRequest& request);
	void afterFrame(Window* window);
	void cancel();
}
