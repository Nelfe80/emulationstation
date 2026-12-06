#include "services/ExternalOverlay.h"

#include "FileData.h"
#include "Scripting.h"
#include "Window.h"
#include "guis/ExternalPanelView.h"
#include "renderers/Renderer.h"
#include "views/ViewController.h"
#include <SDL_video.h>
#include <algorithm>
#include <chrono>
#include <memory>

namespace
{
	using Clock = std::chrono::steady_clock;
	struct Overlay
	{
		Window* window;
		std::string id;
		uint64_t instance;
		int leaseSeconds;
		Clock::time_point expiry;
		std::unique_ptr<ExternalPresentation> presentation;
		bool drewAnimation;
	};
	// Created and rendered exclusively on the UI thread, in opening order.
	std::vector<Overlay> overlays;

	bool readJson(const std::string& body, rapidjson::Document& object)
	{
		return body.size() <= 65536 && body.find('\0') == std::string::npos &&
			!object.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body.c_str()).HasParseError() &&
			object.IsObject();
	}

	auto findOverlay(Window* window, const std::string& id) -> std::vector<Overlay>::iterator
	{
		return std::find_if(overlays.begin(), overlays.end(), [&](const Overlay& o) {
			return o.window == window && o.id == id;
		});
	}

	void publishClose(const Overlay& overlay, const std::string& reason)
	{
		Scripting::publishEvent("overlay-closed", {overlay.id, std::to_string(overlay.instance), reason});
	}

	void expire(Window* window)
	{
		auto now = Clock::now();
		for (auto it = overlays.begin(); it != overlays.end();)
		{
			if (it->window == window && it->expiry <= now)
			{
				publishClose(*it, "expired");
				it = overlays.erase(it);
			}
			else ++it;
		}
	}

	bool visible(Window* window)
	{
		auto sdl = Renderer::getSDLWindow();
		if (!Scripting::externalApiEnabled() || !ViewController::hasInstance() || !sdl ||
			!(SDL_GetWindowFlags(sdl) & SDL_WINDOW_INPUT_FOCUS) || window->isSleeping() ||
			window->isScreenSaverActive() || FileData::GetRunningGame() || GuiComponent::isLaunchTransitionRunning)
			return false;
		// A full-screen external scene owns its complete composition, even if it
		// temporarily opens a child GUI. Ordinary menus keep their input as usual.
		for (auto gui = window->peekGui(); gui; gui = window->getGuiBelow(gui))
			if (gui->getTag() == "external-scene") return false;
		return window->peekGui() != nullptr;
	}
}

bool ExternalOverlay::parseDefinition(const std::string& body, ExternalOverlayDefinition& definition)
{
	rapidjson::Document object;
	ExternalOverlayDefinition next;
	if (!readJson(body, object) || !ExternalPanelSchema::fields(object, {"id","layout","leaseSeconds"}) ||
		!ExternalPanelSchema::stringField(object, "id", next.id, 80, true) || !ExternalPanelSchema::idValid(next.id) ||
		!object.HasMember("layout") || !readExternalPresentation(object["layout"], next.layout))
		return false;
	if (object.HasMember("leaseSeconds"))
	{
		const auto& lease = object["leaseSeconds"];
		if (!lease.IsUint() || lease.GetUint() < 1 || lease.GetUint() > 300) return false;
		next.leaseSeconds = lease.GetInt();
	}
	definition = std::move(next);
	return true;
}

bool ExternalOverlay::parsePatch(const std::string& body, ExternalOverlayPatch& patch)
{
	rapidjson::Document object;
	ExternalOverlayPatch next;
	if (!readJson(body, object) || !ExternalPanelSchema::fields(object, {"layout","keepalive"}) || object.MemberCount() != 1)
		return false;
	if (object.HasMember("keepalive"))
	{
		if (!object["keepalive"].IsBool() || !object["keepalive"].GetBool()) return false;
		next.keepalive = true;
	}
	else if (!readExternalPresentation(object["layout"], next.layout))
		return false;
	patch = std::move(next);
	return true;
}

std::string ExternalOverlay::open(Window* window, const ExternalOverlayDefinition& definition)
{
	expire(window);
	if (!visible(window)) return "frontend-not-ready";
	if (findOverlay(window, definition.id) != overlays.end()) return "overlay-exists";
	if (overlays.size() >= 4) return "overlay-limit";
	if (!validExternalPresentationImages(definition.layout)) return "invalid-image";
	auto view = std::unique_ptr<ExternalPresentation>(new ExternalPresentation(window, definition.layout));
	overlays.push_back({window, definition.id, 0, definition.leaseSeconds,
		Clock::now() + std::chrono::seconds(definition.leaseSeconds), std::move(view), false});
	auto& opened = overlays.back();
	opened.instance = Scripting::publishEvent("overlay-opened", {opened.id});
	if (!opened.instance)
	{
		overlays.pop_back();
		return "frontend-not-ready";
	}
	return "";
}

std::string ExternalOverlay::patch(Window* window, const std::string& id, uint64_t instance, const ExternalOverlayPatch& patch)
{
	expire(window);
	auto it = findOverlay(window, id);
	if (it == overlays.end() || !instance || it->instance != instance) return "overlay-not-found";
	if (!patch.keepalive)
	{
		if (!validExternalPresentationImages(patch.layout)) return "invalid-image";
		it->presentation->replace(patch.layout);
		Scripting::publishEvent("overlay-updated", {id, std::to_string(instance)});
	}
	it->expiry = Clock::now() + std::chrono::seconds(it->leaseSeconds);
	return "";
}

std::string ExternalOverlay::close(Window* window, const std::string& id, uint64_t instance)
{
	expire(window);
	auto it = findOverlay(window, id);
	if (it == overlays.end() || !instance || it->instance != instance) return "overlay-not-found";
	publishClose(*it, "closed");
	overlays.erase(it);
	return "";
}

void ExternalOverlay::render(Window* window)
{
	if (overlays.empty()) return;
	if (!visible(window)) return;
	const auto transform = Transform4x4f::Identity();
	const Vector2f size(static_cast<float>(Renderer::getScreenWidth()), static_cast<float>(Renderer::getScreenHeight()));
	for (auto& overlay : overlays)
	{
		if (overlay.window != window) continue;
		overlay.drewAnimation = overlay.presentation->animating();
		if (overlay.presentation->getSize() != size) overlay.presentation->setSize(size);
		overlay.presentation->render(transform);
	}
}

void ExternalOverlay::clear(Window* window)
{
	for (auto it = overlays.begin(); it != overlays.end();)
	{
		if (it->window == window)
		{
			publishClose(*it, "removed");
			it = overlays.erase(it);
		}
		else ++it;
	}
}

int ExternalOverlay::idleTimeout(Window* window, int timeout)
{
	if (overlays.empty()) return timeout;
	// Leases still end while the frontend is asleep and skips its render pass.
	const auto previousCount = overlays.size();
	if (!Scripting::externalApiEnabled()) clear(window);
	else expire(window);
	if (overlays.size() != previousCount) return 0; // draw the newly uncovered frontend
	if (timeout == 0) return timeout;
	const auto now = Clock::now();
	const bool show = visible(window);
	for (const auto& overlay : overlays)
	{
		if (overlay.window != window) continue;
		auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(overlay.expiry - now).count();
		auto next = std::max(0, static_cast<int>(remaining));
		if (show && (overlay.drewAnimation || overlay.presentation->animating())) next = std::min(next, 16);
		if (timeout < 0 || next < timeout) timeout = next;
	}
	return timeout;
}
