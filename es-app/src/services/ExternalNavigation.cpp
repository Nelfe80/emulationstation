#include "services/ExternalNavigation.h"

#include "FileData.h"
#include "PowerSaver.h"
#include "Scripting.h"
#include "Window.h"
#include "guis/GuiExternalPanel.h"
#include "guis/GuiGameOptions.h"
#include "views/ViewController.h"
#include <SDL_video.h>
#include <chrono>
#include <utility>
#include <vector>

namespace
{
	using Clock = std::chrono::steady_clock;

	struct PendingNavigation
	{
		std::string requestId;
		std::string subject;
		std::vector<std::string> expected;
		std::shared_ptr<const ExternalPanelDefinition> panel;
		bool openGameMenu;
		uint64_t interactionSequence;
		Clock::time_point deadline;
	};

	// There is one frontend. Keeping a single transaction prevents two accepted
	// invitations from competing to select a game and take panel focus.
	std::unique_ptr<PendingNavigation> pending;

	bool available(Window* window)
	{
		auto sdlWindow = Renderer::getSDLWindow();
		return Scripting::externalApiEnabled() && ViewController::hasInstance() &&
			!window->isSleeping() && !window->isScreenSaverActive() &&
			!GuiComponent::isLaunchTransitionRunning && !FileData::GetRunningGame() &&
			sdlWindow && (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_INPUT_FOCUS);
	}

	void report(const std::string& requestId, const std::string& subject, const std::string& error)
	{
		Scripting::publishEvent("command-result", { requestId, "navigate", subject, error });
	}

	void finish(const std::string& error)
	{
		auto completed = std::move(pending);
		PowerSaver::resume();
		report(completed->requestId, completed->subject, error);
	}

	std::string begin(Window* window, const std::string& requestId, const ExternalNavigationRequest& request)
	{
		if (pending) return "navigation-busy";
		if (!available(window)) return "frontend-not-ready";
		auto controller = ViewController::get();
		GuiGameOptions* sourceHost = nullptr;
		GuiComponent* source = nullptr;
		std::string error;
		if (!request.sourcePanel.empty())
		{
			error = GuiExternalPanel::checkNavigationSource(window, request.sourcePanel, request.sourceInstance, sourceHost);
			if (!error.empty()) return error;
			source = window->peekGui();
		}
		else if (window->peekGui() != controller || !controller->isExternalFrontendReady())
			return "frontend-not-ready";

		// Resolve identity and panel resources before dismissing an invitation.
		// The target's frontend pointers are used only within this UI-thread call.
		ExternalGameTarget target;
		error = controller->resolveExternalGame(request.system, request.path, request.collection, request.view, target);
		if (!error.empty()) return error;
		if (request.panel)
		{
			error = GuiExternalPanel::checkDefinition(window, *request.panel, source);
			if (!error.empty()) return error;
		}
		std::unique_ptr<PendingNavigation> next(new PendingNavigation{
			requestId, request.path.empty() ? request.system : request.path, target.selection, request.panel,
			request.openGameMenu, 0, Clock::now() + std::chrono::seconds(5) });

		if (source)
		{
			error = GuiExternalPanel::close(window, request.sourcePanel, request.sourceInstance);
			if (!error.empty()) return error;
			if (sourceHost)
				sourceHost->close();
		}
		error = controller->navigateExternalGame(target);
		if (!error.empty()) return error;

		next->interactionSequence = window->getInteractionSequence();
		pending = std::move(next);
		PowerSaver::pause();
		Scripting::publishEvent("navigation-started", { requestId, request.system, request.collection, request.path });
		return {};
	}

	std::string openDestination(Window* window, ViewController* controller, uint64_t sequence)
	{
		if (!pending->panel) return {};
		auto definition = *pending->panel;
		definition.selectionSequence = sequence;
		std::unique_ptr<GuiGameOptions> host;
		if (pending->openGameMenu)
		{
			auto game = controller->settledExternalGame(pending->expected);
			if (!game) return "selection-changed";
			host.reset(new GuiGameOptions(window, game));
			if (!host->getExternalInstance() || !host->matchesExternalSelection(sequence))
				return "selection-changed";
			definition.gameMenuInstance = host->getExternalInstance();
			window->pushGui(host.get());
		}
		auto error = GuiExternalPanel::open(window, definition);
		if (error.empty())
			host.release(); // A successful host now lives on the native GUI stack.
		return error;
	}
}

void ExternalNavigation::start(Window* window, const std::string& requestId, const ExternalNavigationRequest& request)
{
	const auto& subject = request.path.empty() ? request.system : request.path;
	try
	{
		auto error = begin(window, requestId, request);
		if (!error.empty()) report(requestId, subject, error);
	}
	catch (...)
	{
		if (pending && pending->requestId == requestId)
			finish("internal-error");
		else
			report(requestId, subject, "internal-error");
	}
}

void ExternalNavigation::afterFrame(Window* window)
{
	if (!pending) return;
	try
	{
		auto controller = ViewController::get();
		if (!available(window) || window->peekGui() != controller ||
			window->getInteractionSequence() != pending->interactionSequence)
		{
			finish("navigation-interrupted");
			return;
		}
		if (Clock::now() >= pending->deadline)
		{
			finish("navigation-timeout");
			return;
		}

		auto sequence = controller->settledExternalSelectionSequence(pending->expected);
		auto selection = controller->getExternalSelection();
		if (!sequence)
		{
			// A published, settled selection elsewhere takes precedence, including
			// a selection change caused by a library refresh without user input.
			if (controller->settledExternalSelectionSequence(selection))
				finish("navigation-interrupted");
			return;
		}
		auto error = openDestination(window, controller, sequence);
		if (error.empty())
		{
			selection.insert(selection.begin(), pending->requestId);
			selection.push_back(std::to_string(sequence));
			Scripting::publishEvent("navigation-completed", selection);
		}
		finish(error);
	}
	catch (...)
	{
		if (pending) finish("internal-error");
	}
}

void ExternalNavigation::cancel()
{
	if (pending) finish("navigation-interrupted");
}
