#include "guis/GuiExternalScene.h"

#include "FileData.h"
#include "LocaleES.h"
#include "PowerSaver.h"
#include "Scripting.h"
#include "Window.h"
#include "components/ButtonComponent.h"
#include "guis/ExternalPanelView.h"
#include "renderers/Renderer.h"
#include "views/ViewController.h"
#include <SDL_keycode.h>
#include <algorithm>
#include <set>

namespace
{
	bool parseBody(const std::string& body, rapidjson::Document& doc)
	{
		return body.size() <= 65536 && body.find('\0') == std::string::npos &&
			!doc.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body.c_str()).HasParseError();
	}

	bool readActions(const rapidjson::Value& rows, std::vector<ExternalSceneAction>& actions)
	{
		if (!rows.IsArray() || rows.Size() > 8)
			return false;
		std::set<std::string> ids;
		for (const auto& row : rows.GetArray())
		{
			ExternalSceneAction action;
			if (!ExternalPanelSchema::fields(row, { "id", "label" }) ||
				!ExternalPanelSchema::stringField(row, "id", action.id, 80, true) ||
				!ExternalPanelSchema::idValid(action.id) || !ids.insert(action.id).second ||
				!ExternalPanelSchema::stringField(row, "label", action.label, 160, true))
				return false;
			actions.push_back(std::move(action));
		}
		return true;
	}

	bool matchesRestoredGame(uint64_t session, FileData* game)
	{
		if (!session) return true;
		const auto lifecycle = Scripting::getEvents(0, "").lifecycle;
		auto source = game->getSourceFileData();
		return source && lifecycle.name == "frontend-restored" && lifecycle.arguments.size() == 3 &&
			lifecycle.arguments[0] == std::to_string(session) && lifecycle.arguments[1] == source->getPath() &&
			lifecycle.arguments[2] == source->getSystemName();
	}
}

bool GuiExternalScene::parseDefinition(const std::string& body, ExternalSceneDefinition& definition)
{
	rapidjson::Document doc;
	if (!parseBody(body, doc) ||
		!ExternalPanelSchema::fields(doc, { "id", "phase", "selectionSequence", "session", "leaseSeconds", "layout", "actions" }) ||
		!ExternalPanelSchema::stringField(doc, "id", definition.id, 80, true) || !ExternalPanelSchema::idValid(definition.id) ||
		!ExternalPanelSchema::stringField(doc, "phase", definition.phase, 16, true) ||
		(definition.phase != "before-launch" && definition.phase != "result") ||
		!doc.HasMember("selectionSequence") || !doc["selectionSequence"].IsUint64() || !doc["selectionSequence"].GetUint64() ||
		!doc.HasMember("layout") || !readExternalPresentation(doc["layout"], definition.layout))
		return false;
	definition.selectionSequence = doc["selectionSequence"].GetUint64();
	if ((definition.phase == "result") != doc.HasMember("session"))
		return false;
	if (doc.HasMember("session"))
	{
		if (!doc["session"].IsUint64() || !doc["session"].GetUint64()) return false;
		definition.session = doc["session"].GetUint64();
	}
	if (doc.HasMember("leaseSeconds"))
	{
		if (!doc["leaseSeconds"].IsInt() || doc["leaseSeconds"].GetInt() < 5 || doc["leaseSeconds"].GetInt() > 300)
			return false;
		definition.leaseSeconds = doc["leaseSeconds"].GetInt();
	}
	return !doc.HasMember("actions") || readActions(doc["actions"], definition.actions);
}

bool GuiExternalScene::parsePatch(const std::string& body, ExternalScenePatch& patch)
{
	rapidjson::Document doc;
	if (!parseBody(body, doc) || !ExternalPanelSchema::fields(doc, { "keepalive", "layout", "actions" }))
		return false;
	if (doc.HasMember("keepalive"))
		return doc.MemberCount() == 1 && doc["keepalive"].IsBool() && doc["keepalive"].GetBool();
	if (doc.HasMember("layout"))
	{
		patch.layout = std::make_shared<ExternalPresentationLayout>();
		if (!readExternalPresentation(doc["layout"], *patch.layout)) return false;
	}
	patch.replaceActions = doc.HasMember("actions");
	if (patch.replaceActions && !readActions(doc["actions"], patch.actions)) return false;
	return patch.layout || patch.replaceActions;
}

GuiExternalScene::GuiExternalScene(Window* window, const ExternalSceneDefinition& definition)
	: GuiComponent(window), mId(definition.id), mSelectionSequence(definition.selectionSequence),
	  mSession(definition.session), mLeaseSeconds(definition.leaseSeconds), mPresentation(window, definition.layout)
{
	setTag("external-scene");
	setSize(static_cast<float>(Renderer::getScreenWidth()), static_cast<float>(Renderer::getScreenHeight()));
	mPresentation.setSize(mSize.x(), mSize.y());
	addChild(&mPresentation);
	setActions(definition.actions);
	renew();
	PowerSaver::pause();
}

GuiExternalScene::~GuiExternalScene()
{
	PowerSaver::resume();
	if (mInstance)
		Scripting::publishEvent("scene-closed", { mId, std::to_string(mInstance), mCloseReason.empty() ? "removed" : mCloseReason });
}

void GuiExternalScene::renew()
{
	mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(mLeaseSeconds);
}

void GuiExternalScene::setActions(const std::vector<ExternalSceneAction>& actions)
{
	const auto previous = mButtons.empty() ? std::string() : mActionIds[mSelected];
	std::vector<std::unique_ptr<ButtonComponent>> buttons;
	std::vector<std::string> ids;
	const size_t columns = std::min<size_t>(4, actions.size());
	for (size_t i = 0; i < actions.size(); ++i)
	{
		const auto& action = actions[i];
		auto button = std::unique_ptr<ButtonComponent>(new ButtonComponent(mWindow, action.label, action.label,
			[this, i]() { activateAction(i); }, false));
		const auto width = mSize.x() * 0.92f / columns;
		const auto rowHeight = mSize.y() * 0.072f;
		const auto rows = (actions.size() + columns - 1) / columns;
		button->setSize(width - mSize.x() * 0.008f, rowHeight * 0.90f);
		button->setPosition(mSize.x() * 0.04f + static_cast<float>(i % columns) * width,
			mSize.y() * 0.91f - static_cast<float>(rows - i / columns) * rowHeight);
		ids.push_back(action.id);
		buttons.push_back(std::move(button));
	}
	mButtons.swap(buttons);
	mActionIds.swap(ids);
	auto same = std::find(mActionIds.begin(), mActionIds.end(), previous);
	mSelected = same == mActionIds.end() ? 0 : static_cast<size_t>(same - mActionIds.begin());
	for (const auto& button : mButtons) addChild(button.get());
	if (!mButtons.empty()) mButtons[mSelected]->onFocusGained();
}

void GuiExternalScene::selectAction(size_t index)
{
	if (index >= mButtons.size() || mSelected == index) return;
	mButtons[mSelected]->onFocusLost();
	mSelected = index;
	mButtons[mSelected]->onFocusGained();
	updateHelpPrompts();
}

void GuiExternalScene::activateAction(size_t index)
{
	if (!mPresented || !mCloseReason.empty() || index >= mButtons.size() || mWindow->peekGui() != this ||
		std::chrono::steady_clock::now() >= mDeadline) return;
	selectAction(index);
	Scripting::publishEvent("scene-action", { mId, mActionIds[index], std::to_string(mInstance) });
}

bool GuiExternalScene::input(InputConfig* config, Input input)
{
	if (!config || !mCloseReason.empty()) return true;
	if (config->isMappedTo(BUTTON_OK, input))
	{
		if (input.value && !mConfirmHeld) activateAction(mSelected);
		mConfirmHeld = input.value != 0;
		return true;
	}
	if (!input.value) return true;
	if (config->isMappedTo(BUTTON_BACK, input) ||
		(config->getDeviceId() == DEVICE_KEYBOARD && input.id == SDLK_ESCAPE))
		mCloseReason = "back";
	else if (config->isMappedLike("left", input) && mSelected > 0)
		selectAction(mSelected - 1);
	else if (config->isMappedLike("right", input))
		selectAction(mSelected + 1);
	else if (config->isMappedLike("up", input) && mSelected >= 4)
		selectAction(mSelected - 4);
	else if (config->isMappedLike("down", input))
		selectAction(mSelected + 4);
	return true;
}

std::vector<HelpPrompt> GuiExternalScene::getHelpPrompts()
{
	std::vector<HelpPrompt> prompts;
	if (mButtons.size() > 1) prompts.emplace_back("up/down/left/right", _("choose"));
	if (!mButtons.empty()) prompts.emplace_back(BUTTON_OK, mButtons[mSelected]->getText());
	prompts.emplace_back(BUTTON_BACK, _("back"));
	return prompts;
}

void GuiExternalScene::topWindow(bool isTop)
{
	GuiComponent::topWindow(isTop);
	if (!isTop && mInstance) mCloseReason = "interrupted";
}

void GuiExternalScene::update(int deltaTime)
{
	if (mCloseReason.empty() && std::chrono::steady_clock::now() >= mDeadline) mCloseReason = "expired";
	if (!mCloseReason.empty())
	{
		delete this;
		return;
	}
	GuiComponent::update(deltaTime);
}

void GuiExternalScene::render(const Transform4x4f& parent)
{
	const auto transform = parent * getTransform();
	Renderer::setMatrix(transform);
	Renderer::drawRect(0, 0, mSize.x(), mSize.y(), 0x000000FF);
	mPresentation.render(transform);
	for (const auto& button : mButtons)
	{
		Renderer::pushClipRect(Renderer::getScreenRect(transform * button->getTransform(), button->getSize()));
		button->render(transform);
		Renderer::popClipRect();
	}
	mDrewSettledFrame = !mPresentation.animating();
}

void GuiExternalScene::afterFrame(Window* window)
{
	auto scene = dynamic_cast<GuiExternalScene*>(window->peekGui());
	if (scene && !scene->mPresented && scene->mDrewSettledFrame && scene->mInstance && scene->mCloseReason.empty() &&
		!window->isSleeping() && ViewController::get()->gameForExternalScene(scene->mSelectionSequence, scene))
	{
		scene->mPresented = true;
		Scripting::publishEvent("scene-presented", { scene->mId, std::to_string(scene->mInstance) });
	}
}

GuiExternalScene* GuiExternalScene::find(Window* window, const std::string& id, uint64_t instance)
{
	auto scene = dynamic_cast<GuiExternalScene*>(window->peekGui());
	return scene && scene->mId == id && scene->mInstance == instance && scene->mCloseReason.empty() &&
		std::chrono::steady_clock::now() < scene->mDeadline ? scene : nullptr;
}

std::string GuiExternalScene::open(Window* window, const ExternalSceneDefinition& definition)
{
	if (!ViewController::hasInstance() || window->isSleeping() || !ViewController::get()->isExternalFrontendReady())
		return "frontend-not-ready";
	auto controller = ViewController::get();
	auto game = controller->gameForExternalScene(definition.selectionSequence, controller);
	if (!game) return "selection-changed";
	if (!matchesRestoredGame(definition.session, game)) return "session-changed";
	if (!validExternalPresentationImages(definition.layout)) return "invalid-image";
	std::unique_ptr<GuiExternalScene> scene(new GuiExternalScene(window, definition));
	window->pushGui(scene.get());
	scene->mInstance = Scripting::publishEvent("scene-opened", { definition.id, definition.phase,
		std::to_string(definition.selectionSequence), std::to_string(definition.session) });
	if (!scene->mInstance) return "event-unavailable";
	scene.release();
	return {};
}

std::string GuiExternalScene::patch(Window* window, const std::string& id, uint64_t instance, const ExternalScenePatch& patch)
{
	auto scene = find(window, id, instance);
	if (!scene) return "scene-not-found";
	if (patch.layout && !validExternalPresentationImages(*patch.layout)) return "invalid-image";
	if (!ViewController::get()->gameForExternalScene(scene->mSelectionSequence, scene)) return "selection-changed";
	if (patch.layout) scene->mPresentation.replace(*patch.layout);
	if (patch.replaceActions) scene->setActions(patch.actions);
	scene->renew();
	if (patch.layout || patch.replaceActions)
	{
		scene->mDrewSettledFrame = false;
		scene->mPresented = false;
		scene->updateHelpPrompts();
		Scripting::publishEvent("scene-updated", { id, std::to_string(instance) });
	}
	return {};
}

std::string GuiExternalScene::close(Window* window, const std::string& id, uint64_t instance)
{
	auto scene = find(window, id, instance);
	if (!scene) return "scene-not-found";
	scene->mCloseReason = "closed";
	delete scene;
	return {};
}

std::string GuiExternalScene::launch(Window* window, const std::string& id, uint64_t instance)
{
	auto scene = find(window, id, instance);
	if (!scene) return "scene-not-found";
	auto controller = ViewController::get();
	if (!scene->mPresented || window->isSleeping() || window->getGuiBelow(scene) != controller)
		return "scene-not-ready";
	auto game = controller->gameForExternalScene(scene->mSelectionSequence, scene);
	if (!game) return "selection-changed";
	if (!matchesRestoredGame(scene->mSession, game)) return "session-changed";

	// Dismiss this exact instance before handing the visible game to the normal
	// native launch path (including save selection, BIOS checks and system command).
	scene->mCloseReason = "launch";
	delete scene;
	controller->launch(game);
	return {};
}
