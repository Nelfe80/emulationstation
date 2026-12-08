#include "guis/GuiExternalPanel.h"
#include "guis/ExternalPanelBrowser.h"
#include "guis/GuiGameOptions.h"

#include "Window.h"
#include "views/ViewController.h"
#include "FileData.h"
#include <SDL_video.h>
#include <SDL_keycode.h>
#include <memory>
#include "Scripting.h"
#include "LocaleES.h"
#include "components/ImageComponent.h"
#include "components/SwitchComponent.h"
#include "components/OptionListComponent.h"
#include "guis/ExternalPresentation.h"
#include <rapidjson/document.h>
#include <algorithm>
#include <set>

namespace
{
	bool readString(const rapidjson::Value& object, const char* key, std::string& result, size_t max, bool required = false)
	{
		if (!object.HasMember(key))
			return !required;
		const auto& value = object[key];
		if (!value.IsString() || value.GetStringLength() > max)
			return false;
		result.assign(value.GetString(), value.GetStringLength());
		return result.find('\0') == std::string::npos && (!required || !result.empty());
	}

	bool readValue(const rapidjson::Value& value, std::string& result)
	{
		if (value.IsBool())
			result = value.GetBool() ? "true" : "false";
		else if (value.IsInt())
			result = std::to_string(value.GetInt());
		else if (value.IsString() && value.GetStringLength() <= 2048)
			result.assign(value.GetString(), value.GetStringLength());
		else
			return false;
		return result.find('\0') == std::string::npos;
	}

	bool validImages(const ExternalPanelNode& node)
	{
		if (!validExternalImagePath(node.image))
			return false;
		return std::all_of(node.children.begin(), node.children.end(), validImages);
	}

	std::shared_ptr<const ExternalPanelSnapshot> readSnapshot(const rapidjson::Value& doc)
	{
		auto data = std::make_shared<ExternalPanelSnapshot>();
		if (!readExternalView(doc["view"], data->view) ||
			!readString(doc, "focusId", data->focusId, 80) ||
			(doc.HasMember("actions") && !readExternalActions(doc["actions"], data->actions)) ||
			!validExternalViewReferences(data->view, data->actions, data->focusId))
			return nullptr;
		return data;
	}

	bool isProgress(const std::string& value)
	{
		return !value.empty() && value.size() <= 3 && value.find_first_not_of("0123456789") == std::string::npos && std::stoi(value) <= 100;
	}

	bool validValue(const ExternalPanelItem& item)
	{
		if (item.type == "switch")
			return item.value == "true" || item.value == "false";
		if (item.type == "progress")
			return isProgress(item.value);
		if (item.type == "option")
			return std::any_of(item.options.begin(), item.options.end(), [&](const std::pair<std::string, std::string>& option) { return option.second == item.value; });
		return true;
	}

	class PanelProgress : public GuiComponent
	{
	public:
		PanelProgress(Window* window) : GuiComponent(window)
		{
			setSize(Renderer::getScreenWidth() * 0.18f, ThemeData::getMenuTheme()->Text.font->getHeight());
		}

		void setProgress(int value) { mProgress = value; }

		void render(const Transform4x4f& parentTrans) override
		{
			auto trans = parentTrans * getTransform();
			Renderer::setMatrix(trans);
			auto color = ThemeData::getMenuTheme()->Text.color;
			float h = mSize.y() * 0.3f;
			float y = (mSize.y() - h) / 2.0f;
			Renderer::drawRect(0, y, mSize.x(), h, (color & 0xFFFFFF00) | 0x40);
			Renderer::drawRect(0, y, mSize.x() * mProgress / 100.0f, h, color);
		}

	private:
		int mProgress = 0;
	};
}

std::vector<GuiExternalPanel*> GuiExternalPanel::sPanels;

bool GuiExternalPanel::validId(const std::string& id)
{
	return !id.empty() && id.size() <= 80 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
}

bool GuiExternalPanel::parseDefinition(const std::string& body, ExternalPanelDefinition& definition)
{
	rapidjson::Document doc;
	return body.size() <= 65536 && body.find('\0') == std::string::npos &&
		!doc.Parse(body.c_str()).HasParseError() && readDefinition(doc, definition);
}

bool GuiExternalPanel::readDefinition(const rapidjson::Value& doc, ExternalPanelDefinition& definition)
{
	if (!doc.IsObject() || !readString(doc, "id", definition.id, 80, true) || !validId(definition.id) ||
		!readString(doc, "title", definition.title, 160, true))
		return false;
	bool hasView = doc.HasMember("view");
	if (hasView == doc.HasMember("components"))
		return false;
	if (hasView)
	{
		if (!ExternalPanelSchema::fields(doc, { "id", "title", "fullscreen", "leaseSeconds", "selectionSequence",
			"dock", "widthPercent", "gameMenuInstance", "view", "actions", "focusId" }))
			return false;
		definition.snapshot = readSnapshot(doc);
		if (!definition.snapshot) return false;
	}
	else if (!doc["components"].IsArray() || doc["components"].Size() > 48 ||
		doc.HasMember("actions") || doc.HasMember("focusId"))
		return false;
	if (doc.HasMember("dock") && (!readString(doc, "dock", definition.dock, 8, true) ||
		(definition.dock != "left" && definition.dock != "right")))
		return false;
	if (doc.HasMember("gameMenuInstance"))
	{
		const auto& instance = doc["gameMenuInstance"];
		if (definition.dock.empty() || !instance.IsUint64() || !instance.GetUint64()) return false;
		definition.gameMenuInstance = instance.GetUint64();
	}
	if (doc.HasMember("widthPercent"))
	{
		const auto& width = doc["widthPercent"];
		if (definition.dock.empty() || !width.IsInt() || width.GetInt() < 25 || width.GetInt() > 75)
			return false;
		definition.widthPercent = width.GetInt();
	}

	if (doc.HasMember("fullscreen"))
	{
		if (!doc["fullscreen"].IsBool())
			return false;
		definition.fullscreen = doc["fullscreen"].GetBool();
		if (definition.fullscreen && !definition.dock.empty()) return false;
	}

	if (doc.HasMember("leaseSeconds"))
	{
		if (!doc["leaseSeconds"].IsInt() || doc["leaseSeconds"].GetInt() < 5 || doc["leaseSeconds"].GetInt() > 300)
			return false;
		definition.leaseSeconds = doc["leaseSeconds"].GetInt();
	}
	if (doc.HasMember("selectionSequence"))
	{
		if (!doc["selectionSequence"].IsUint64() || doc["selectionSequence"].GetUint64() == 0)
			return false;
		definition.selectionSequence = doc["selectionSequence"].GetUint64();
	}

	if (hasView) return true;
	std::set<std::string> ids;
	for (const auto& value : doc["components"].GetArray())
	{
		ExternalPanelItem item;
		if (!value.IsObject() || !readString(value, "id", item.id, 80, true) || !validId(item.id) ||
			!ids.insert(item.id).second || !readString(value, "type", item.type, 16, true) ||
			!readString(value, "label", item.label, 256))
			return false;
		if (item.type == "button")
			item.type = "action";
		if (item.type != "text" && item.type != "action" && item.type != "image" &&
			item.type != "switch" && item.type != "option" && item.type != "progress")
			return false;
		if ((item.type == "action" || item.type == "switch" || item.type == "option") && item.label.empty())
			return false;
		if (value.HasMember("value") && !readValue(value["value"], item.value))
			return false;
		if (value.HasMember("enabled"))
		{
			if (item.type != "action" || !value["enabled"].IsBool())
				return false;
			item.enabled = value["enabled"].GetBool();
		}
		if (item.type == "option")
		{
			if (!value.HasMember("options") || !value["options"].IsArray() || value["options"].Empty() || value["options"].Size() > 32)
				return false;
			std::set<std::string> options;
			for (const auto& option : value["options"].GetArray())
			{
				std::string label, id;
				if (!option.IsObject() || !readString(option, "label", label, 160, true) ||
					!readString(option, "value", id, 160, true) || !options.insert(id).second)
					return false;
				item.options.emplace_back(label, id);
			}
			if (item.value.empty())
				item.value = item.options.front().second;
		}
		if (!validValue(item))
			return false;
		definition.items.push_back(item);
	}
	return true;
}

bool GuiExternalPanel::parsePatch(const std::string& body, ExternalPanelPatch& patch)
{
	rapidjson::Document doc;
	if (body.size() > 65536 || body.find('\0') != std::string::npos || doc.Parse(body.c_str()).HasParseError() || !doc.IsObject())
		return false;
	if (doc.HasMember("view"))
	{
		if (!ExternalPanelSchema::fields(doc, { "view", "actions", "focusId" })) return false;
		patch.snapshot = readSnapshot(doc);
		return patch.snapshot != nullptr;
	}
	if (body.size() > 8192 || doc.HasMember("actions") || doc.HasMember("focusId")) return false;
	if (doc.HasMember("keepalive"))
	{
		if (!doc["keepalive"].IsBool() || !doc["keepalive"].GetBool() || doc.MemberCount() != 1)
			return false;
		patch.keepalive = true;
		return true;
	}
	if (!readString(doc, "component", patch.component, 80, true) || !validId(patch.component))
		return false;
	patch.hasLabel = doc.HasMember("label");
	patch.hasValue = doc.HasMember("value");
	patch.hasEnabled = doc.HasMember("enabled");
	if (patch.hasLabel && !readString(doc, "label", patch.label, 256))
		return false;
	if (patch.hasValue && !readValue(doc["value"], patch.value))
		return false;
	if (patch.hasEnabled)
	{
		if (!doc["enabled"].IsBool())
			return false;
		patch.enabled = doc["enabled"].GetBool();
	}
	return patch.hasLabel || patch.hasValue || patch.hasEnabled;
}

GuiExternalPanel::GuiExternalPanel(Window* window, const ExternalPanelDefinition& definition)
	: GuiComponent(window), mMenu(window, definition.title, Font::get(FONT_SIZE_LARGE), "", false),
	  mId(definition.id), mFullscreen(definition.fullscreen), mDock(definition.dock),
	  mWidthPercent(definition.widthPercent), mLeaseSeconds(definition.leaseSeconds)
{
	if (!mDock.empty()) setTag("external-dock");
	renew();
	mInputAfter = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
	if (definition.snapshot)
	{
		mBrowser.reset(new ExternalPanelBrowser(window, definition.title,
			[this](const std::string& event, const std::string& id) {
				Scripting::publishEvent(event, { mId, id, instanceString() });
			}));
		addChild(mBrowser.get());
		snapshot(*definition.snapshot);
		layout();
		return;
	}
	addChild(&mMenu);
	bool focused = false;
	for (const auto& item : definition.items)
	{
		bool selectable = item.type == "action" || item.type == "switch" || item.type == "option";
		addItem(item, selectable && !focused);
		focused = focused || selectable;
	}
	mMenu.addButton(_("BACK"), _("go back"), [this] { mCloseReason = "back"; mCloseRequested = true; });
	if (!focused)
		mMenu.setCursorToButtons();
	layout();
}

GuiExternalPanel::~GuiExternalPanel()
{
	if (!mDock.empty())
	{
		auto host = dynamic_cast<GuiGameOptions*>(mWindow->getGuiBelow(this));
		if (host) host->detachExternalDock(this);
	}
	sPanels.erase(std::remove(sPanels.begin(), sPanels.end(), this), sPanels.end());
	if (mInstance != 0)
	{
		try { Scripting::publishEvent("panel-closed", { mId, instanceString(), mCloseReason }); }
		catch (...) {}
	}
}

bool GuiExternalPanel::expired() const
{
	return std::chrono::steady_clock::now() >= mDeadline;
}

void GuiExternalPanel::renew()
{
	mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(mLeaseSeconds);
}

std::string GuiExternalPanel::instanceString() const
{
	return std::to_string(mInstance);
}

void GuiExternalPanel::update(int deltaTime)
{
	if (mCloseRequested || expired())
	{
		if (!mCloseRequested)
			mCloseReason = "expired";
		delete this;
		return;
	}
	if (mBrowser && mWindow->peekGui() == this)
	{
		auto window = Renderer::getSDLWindow();
		if (window && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS))
			mInputMap.update([this](const ExternalPanelBinding& b, const std::string& id) { publishInput(b, id); });
		else
			mInputMap.cancel();
	}
	GuiComponent::update(deltaTime);
}

void GuiExternalPanel::topWindow(bool isTop)
{
	GuiComponent::topWindow(isTop);
	mInputMap.cancel();
	if (isTop)
		mInputAfter = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
}

void GuiExternalPanel::layout()
{
	float screenW = Renderer::getScreenWidth(), screenH = Renderer::getScreenHeight();
	setSize(screenW, screenH);
	GuiComponent* content = &mMenu;
	if (mBrowser)
		content = mBrowser.get();
	else
		mMenu.updateSize();
	if (!mDock.empty())
	{
		float height = screenH;
		if (mBrowser)
		{
			const auto help = getHelpStyle();
			// Leave the frontend's bottom help strip visible on either side of the Extended menu.
			if (help.position.y() > screenH * .7f && help.position.y() <= screenH)
				height = help.position.y() - (help.font ? help.font->getHeight() * help.origin.y() : 0.f) - .018f * screenH;
		}
		content->setSize(screenW * mWidthPercent / 100.f, height);
		content->setPosition(mDock == "left" ? 0 : screenW - content->getSize().x(), 0);
		return;
	}
	if (mBrowser && !mFullscreen) content->setSize(screenW * .76f, screenH * .82f);
	if (mFullscreen) content->setSize(screenW, screenH);
	content->setPosition((screenW - content->getSize().x()) / 2.f, (screenH - content->getSize().y()) / 2.f);
}

void GuiExternalPanel::addItem(const ExternalPanelItem& item, bool setCursor)
{
	Row row;
	row.spec = item;
	ComponentListRow entry;
	auto theme = ThemeData::getMenuTheme();
	if (item.type != "image")
	{
		row.label = std::make_shared<TextComponent>(mWindow, item.label, theme->Text.font, theme->Text.color);
		entry.addElement(row.label, true);
	}
	entry.selectable = item.type == "action" || item.type == "switch" || item.type == "option";

	if (item.type == "action")
	{
		entry.makeAcceptInputHandler([this, id = item.id]
		{
			if (mRows.at(id).spec.enabled)
				Scripting::publishEvent("panel-action", { mId, id, instanceString() });
		});
	}
	else if (item.type == "switch")
	{
		auto control = std::make_shared<SwitchComponent>(mWindow, item.value == "true");
		auto ptr = control.get();
		control->setOnChangedCallback([this, id = item.id, ptr]
		{
			if (!mUpdating)
			{
				mRows.at(id).spec.value = ptr->getValue();
				Scripting::publishEvent("panel-change", { mId, id, ptr->getValue(), instanceString() });
			}
		});
		row.value = control;
	}
	else if (item.type == "option")
	{
		auto control = std::make_shared<OptionListComponent<std::string>>(mWindow, item.label);
		for (const auto& option : item.options)
			control->add(option.first, option.second, option.second == item.value, false);
		control->setSelectedChangedCallback([this, id = item.id](const std::string& value)
		{
			if (!mUpdating)
			{
				mRows.at(id).spec.value = value;
				Scripting::publishEvent("panel-change", { mId, id, value, instanceString() });
			}
		});
		row.value = control;
	}
	else if (item.type == "image")
	{
		auto image = std::make_shared<ImageComponent>(mWindow);
		image->setMaxSize(std::min(Renderer::getScreenWidth() * 0.8f, Renderer::getScreenHeight() * 0.8f), Renderer::getScreenHeight() * 0.25f);
		entry.addElement(std::make_shared<GuiComponent>(mWindow), true);
		row.value = image;
	}
	else if (item.type == "progress")
		row.value = std::make_shared<PanelProgress>(mWindow);

	if (row.value != nullptr)
		entry.addElement(row.value, false);
	mRows.emplace(item.id, row);
	mUpdating = true;
	updateRow(mRows.at(item.id));
	mUpdating = false;
	mMenu.addRow(entry, setCursor, true, item.id);
}

void GuiExternalPanel::updateRow(Row& row)
{
	auto& item = row.spec;
	if (row.label != nullptr)
	{
		std::string label = item.label;
		if (item.type == "text" && !item.value.empty())
			label += (label.empty() ? "" : ": ") + item.value;
		if (item.type == "progress")
			label += (label.empty() ? "" : ": ") + item.value + "%";
		row.label->setText(label);
		auto color = ThemeData::getMenuTheme()->Text.color;
		row.label->setColor(item.enabled ? color : (color & 0xFFFFFF00) | 0x70);
	}
	if (item.type == "image")
	{
		auto image = std::static_pointer_cast<ImageComponent>(row.value);
		image->setImage(item.value, false, image->getMaxSizeInfo(), true, false);
	}
	else if (item.type == "progress")
		std::static_pointer_cast<PanelProgress>(row.value)->setProgress(std::stoi(item.value));
	else if (item.type == "switch")
		std::static_pointer_cast<SwitchComponent>(row.value)->setState(item.value == "true");
	else if (item.type == "option")
	{
		auto control = std::static_pointer_cast<OptionListComponent<std::string>>(row.value);
		if (control->getSelected() != item.value)
		{
			control->setSelectedChangedCallback(nullptr);
			control->clear();
			for (const auto& option : item.options)
				control->add(option.first, option.second, option.second == item.value, false);
			control->setSelectedChangedCallback([this, id = item.id](const std::string& value)
			{
				if (!mUpdating)
				{
					mRows.at(id).spec.value = value;
					Scripting::publishEvent("panel-change", { mId, id, value, instanceString() });
				}
			});
		}
	}
}

bool GuiExternalPanel::applyPatch(const ExternalPanelPatch& patch)
{
	auto it = mRows.find(patch.component);
	if (it == mRows.end())
		return false;
	auto next = it->second.spec;
	if (patch.hasLabel)
		next.label = patch.label;
	if (patch.hasValue)
		next.value = patch.value;
	if (patch.hasEnabled)
	{
		if (next.type != "action")
			return false;
		next.enabled = patch.enabled;
	}
	if ((next.type == "action" || next.type == "switch" || next.type == "option") && next.label.empty())
		return false;
	if (!validValue(next) || (next.type == "image" && !validExternalImagePath(next.value)))
		return false;
	it->second.spec = next;
	mUpdating = true;
	updateRow(it->second);
	mUpdating = false;
	layout();
	return true;
}

void GuiExternalPanel::snapshot(const ExternalPanelSnapshot& data)
{
	// Live scores and timers can refresh while a player is holding a button.
	const auto previous = mBrowser->focusPath();
	mBrowser->replace(data.view, data.focusId);
	const auto& current = mBrowser->focusPath();
	if (previous != current ||
		ExternalPanelInputMap::applicable(mActions, previous) != ExternalPanelInputMap::applicable(data.actions, current))
		mInputMap.cancel();
	mActions = data.actions;
}

void GuiExternalPanel::publishInput(const ExternalPanelBinding& binding, const std::string& focusId)
{
	Scripting::publishEvent("panel-input", { mId, focusId, binding.id, binding.gesture, instanceString() });
}

void GuiExternalPanel::focusChanged(const std::vector<std::string>& previous)
{
	const auto& path = mBrowser->focusPath();
	if (previous == path) return;
	mInputMap.cancel();
	if (!path.empty()) Scripting::publishEvent("panel-focus", { mId, path.back(), instanceString() });
	updateHelpPrompts();
}

bool GuiExternalPanel::input(InputConfig* config, Input input)
{
	if (config == nullptr || mCloseRequested)
		return true;
	auto host = mDock.empty() ? nullptr : dynamic_cast<GuiGameOptions*>(mWindow->getGuiBelow(this));
	if (host && host->ownsDockInput(this)) return host->routeDockInput(this, config, input);

	const bool back = input.value != 0 && config->isMappedTo(BUTTON_BACK, input);
	const bool escape = input.value != 0 && ((config->getDeviceId() == DEVICE_KEYBOARD && input.id == SDLK_ESCAPE) ||
		(!config->isConfigured() && input.type == TYPE_BUTTON));
	if (mBrowser && (escape || back) && mBrowser->nested())
	{
		auto previous = mBrowser->focusPath();
		mBrowser->back();
		focusChanged(previous);
		return true;
	}

	if (mBrowser && !escape)
	{
		if (input.value && !back && std::chrono::steady_clock::now() < mInputAfter) return true;
		const auto& path = mBrowser->focusPath();
		if (mInputMap.handle(input.device, static_cast<int>(input.type), input.id, input.value != 0,
			mActions, path, [&](const std::string& button) {
				if (button == "accept") return config->isMappedTo(BUTTON_OK, input);
				if (button == "back") return config->isMappedTo(BUTTON_BACK, input);
				return config->isMappedLike(button, input);
			}, [this](const ExternalPanelBinding& b, const std::string& id) { publishInput(b, id); }))
			return true;
	}

	if (escape || back)
	{
		mCloseReason = "back";
		mCloseRequested = true;
		return true;
	}
	if (input.value && config->isMappedTo(BUTTON_OK, input) && std::chrono::steady_clock::now() < mInputAfter)
		return true;

	const bool towardMenu = host && input.value && config->isMappedLike(mDock == "left" ? "right" : "left", input);
	if (mBrowser)
	{
		auto previous = mBrowser->focusPath();
		if (mBrowser->navigate(config, input))
			focusChanged(previous);
		else if (towardMenu && mBrowser->canYieldToMenu())
		{
			mInputMap.cancel();
			host->focusGameMenu(this);
		}
		return true;
	}
	if (towardMenu && host->focusGameMenu(this)) return true;
	GuiComponent::input(config, input);
	return true;
}

std::vector<HelpPrompt> GuiExternalPanel::getHelpPrompts()
{
	auto host = mDock.empty() ? nullptr : dynamic_cast<GuiGameOptions*>(mWindow->getGuiBelow(this));
	if (host && host->ownsDockInput(this)) return host->getHelpPrompts();

	std::vector<HelpPrompt> prompts;
	if (mBrowser)
	{
		auto bindings = ExternalPanelInputMap::applicable(mActions, mBrowser->focusPath());
		std::map<std::string, std::string> labels;
		for (const auto& b : bindings)
		{
			const std::string button = b.button == "accept" ? BUTTON_OK : (b.button == "back" ? BUTTON_BACK : b.button);
			if (b.button == "back" && mBrowser->nested()) continue;
			auto& label = labels[button];
			if (!label.empty()) label += " · ";
			if (b.button == "l3") label += "L3 ";
			if (b.button == "r3") label += "R3 ";
			if (b.gesture == "hold") label += _("HOLD") + " ";
			label += b.label;
		}
		for (const auto& axis : {std::make_pair("up", "down"), std::make_pair("left", "right")})
		{
			auto first = labels.find(axis.first), second = labels.find(axis.second);
			std::string pair = std::string(axis.first) + "/" + axis.second;
			if (first == labels.end() && second == labels.end())
				prompts.emplace_back(pair, _("choose"));
			else if (first != labels.end() && second != labels.end() && first->second == second->second)
			{
				prompts.emplace_back(pair, first->second);
				labels.erase(first);
				labels.erase(second);
			}
		}
		if (!labels.count(BUTTON_OK)) prompts.emplace_back(BUTTON_OK, _("select"));
		for (const auto& label : labels) prompts.emplace_back(label.first, label.second);
	}
	else prompts = mMenu.getHelpPrompts();
	if (host && (!mBrowser || mBrowser->canYieldToMenu()))
		prompts.emplace_back(mDock == "left" ? "right" : "left", _("GAME OPTIONS"));
	if (std::none_of(prompts.begin(), prompts.end(), [](const HelpPrompt& prompt) { return prompt.first == BUTTON_BACK; }))
		prompts.emplace_back(BUTTON_BACK, _("back"));
	return prompts;
}

GuiExternalPanel* GuiExternalPanel::find(Window* window, const std::string& id)
{
	for (auto panel : sPanels)
		if (panel->mWindow == window && panel->mId == id)
			return panel;
	return nullptr;
}

std::string GuiExternalPanel::checkNavigationSource(Window* window, const std::string& id, uint64_t instance, GuiGameOptions*& host)
{
	host = nullptr;
	auto source = find(window, id);
	if (!source || source->mInstance != instance || source->mCloseRequested || source->expired() || window->peekGui() != source)
		return "source-panel-changed";

	auto below = window->getGuiBelow(source);
	if (below == ViewController::get())
		return {};
	host = dynamic_cast<GuiGameOptions*>(below);
	if (!source->mDock.empty() && host && window->getGuiBelow(host) == ViewController::get())
		return {};
	return "frontend-not-ready";
}

std::string GuiExternalPanel::checkDefinition(Window* window, const ExternalPanelDefinition& definition, GuiComponent* replacing)
{
	auto existing = find(window, definition.id);
	if (existing && existing != replacing)
		return "panel-exists";
	if (!replacing && sPanels.size() >= 4)
		return "panel-limit";
	if (definition.snapshot && !validImages(definition.snapshot->view))
		return "invalid-image";
	for (const auto& item : definition.items)
		if (item.type == "image" && !validExternalImagePath(item.value))
			return "invalid-image";
	return {};
}

std::string GuiExternalPanel::open(Window* window, const ExternalPanelDefinition& definition)
{
	auto top = window->peekGui();
	auto controller = ViewController::get();
	auto parent = dynamic_cast<GuiExternalPanel*>(top);
	auto gameMenu = definition.dock.empty() ? nullptr : dynamic_cast<GuiGameOptions*>(top);
	auto sdlWindow = Renderer::getSDLWindow();
	if (!Scripting::externalApiEnabled() || top == nullptr || controller == nullptr ||
		GuiComponent::isLaunchTransitionRunning || FileData::GetRunningGame() != nullptr ||
		window->isSleeping() || window->isScreenSaverActive() || sdlWindow == nullptr ||
		(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_INPUT_FOCUS) == 0)
		return "frontend-not-ready";
	if (definition.gameMenuInstance && (!gameMenu || gameMenu->getExternalInstance() != definition.gameMenuInstance))
		return "game-menu-changed";
	if (!parent && !gameMenu && (top != controller || !controller->isExternalFrontendReady()))
		return "frontend-not-ready";
	if (parent != nullptr && (parent->mCloseRequested || parent->expired()))
		return "parent-closing";
	if (definition.selectionSequence != 0 && !(gameMenu ? gameMenu->matchesExternalSelection(definition.selectionSequence)
		: controller->matchesExternalSelection(definition.selectionSequence)))
		return "selection-changed";
	auto error = checkDefinition(window, definition);
	if (!error.empty()) return error;

	std::unique_ptr<GuiExternalPanel> panel(new GuiExternalPanel(window, definition));
	sPanels.push_back(panel.get());
	window->pushGui(panel.get());
	panel->mInstance = Scripting::publishEvent("panel-opened", { definition.id });
	if (panel->mInstance == 0)
		return "event-unavailable";
	if (gameMenu) gameMenu->attachExternalDock(panel.get(), definition.dock, definition.widthPercent);
	panel.release();
	return "";
}

std::string GuiExternalPanel::patch(Window* window, const std::string& id, uint64_t instance, const ExternalPanelPatch& patch)
{
	auto panel = find(window, id);
	if (panel == nullptr || panel->mInstance != instance)
		return "panel-not-found";
	if (panel->mCloseRequested || panel->expired())
		return "panel-closing";
	if (patch.keepalive)
	{
		panel->renew();
		return "";
	}
	if (window->peekGui() != panel || GuiComponent::isLaunchTransitionRunning || FileData::GetRunningGame() != nullptr)
		return "panel-not-active";
	if (patch.snapshot)
	{
		if (!panel->mBrowser || !validImages(patch.snapshot->view)) return "invalid-patch";
		panel->snapshot(*patch.snapshot);
		panel->updateHelpPrompts();
	}
	else if (panel->mBrowser || !panel->applyPatch(patch))
		return "invalid-patch";
	panel->renew();
	Scripting::publishEvent("panel-updated", { id, patch.snapshot ? patch.snapshot->view.id : patch.component, panel->instanceString() });
	return "";
}

std::string GuiExternalPanel::close(Window* window, const std::string& id, uint64_t instance)
{
	auto panel = find(window, id);
	if (panel == nullptr || panel->mInstance != instance)
		return "panel-not-found";
	if (window->peekGui() != panel)
		return "panel-not-active";
	panel->mCloseReason = "closed";
	delete panel;
	return "";
}
