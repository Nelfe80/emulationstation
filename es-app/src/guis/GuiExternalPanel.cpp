#include "guis/GuiExternalPanel.h"

#include "Window.h"
#include "Scripting.h"
#include "LocaleES.h"
#include "components/ImageComponent.h"
#include "components/SwitchComponent.h"
#include "components/OptionListComponent.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"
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

	bool isLocalImage(const std::string& path)
	{
		if (path.empty())
			return true;
		if (path.find("://") != std::string::npos || path.find("//") == 0 || path.find("\\\\") == 0)
			return false;
		auto ext = Utils::String::toLower(Utils::FileSystem::getExtension(path));
		return (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".gif") &&
			Utils::FileSystem::isRegularFile(path);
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
	if (body.size() > 65536 || doc.Parse(body.c_str()).HasParseError() || !doc.IsObject() ||
		!readString(doc, "id", definition.id, 80, true) || !validId(definition.id) ||
		!readString(doc, "title", definition.title, 160, true) ||
		!doc.HasMember("components") || !doc["components"].IsArray() || doc["components"].Size() > 48)
		return false;

	if (doc.HasMember("fullscreen"))
	{
		if (!doc["fullscreen"].IsBool())
			return false;
		definition.fullscreen = doc["fullscreen"].GetBool();
	}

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
	if (body.size() > 8192 || doc.Parse(body.c_str()).HasParseError() || !doc.IsObject() ||
		!readString(doc, "component", patch.component, 80, true) || !validId(patch.component))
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
	  mId(definition.id), mFullscreen(definition.fullscreen)
{
	addChild(&mMenu);
	bool focused = false;
	for (const auto& item : definition.items)
	{
		bool selectable = item.type == "action" || item.type == "switch" || item.type == "option";
		addItem(item, selectable && !focused);
		focused = focused || selectable;
	}
	mMenu.addButton(_("BACK"), _("go back"), [this] { delete this; });
	if (!focused)
		mMenu.setCursorToButtons();
	layout();
}

GuiExternalPanel::~GuiExternalPanel()
{
	sPanels.erase(std::remove(sPanels.begin(), sPanels.end(), this), sPanels.end());
	Scripting::publishEvent("panel-closed", { mId });
}

void GuiExternalPanel::layout()
{
	mMenu.updateSize();
	if (mFullscreen)
		mMenu.setSize(Renderer::getScreenWidth(), Renderer::getScreenHeight());
	setSize(Renderer::getScreenWidth(), Renderer::getScreenHeight());
	mMenu.setPosition((mSize.x() - mMenu.getSize().x()) / 2.0f, (mSize.y() - mMenu.getSize().y()) / 2.0f);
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
				Scripting::publishEvent("panel-action", { mId, id });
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
				Scripting::publishEvent("panel-change", { mId, id, ptr->getValue() });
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
				Scripting::publishEvent("panel-change", { mId, id, value });
			}
		});
		row.value = control;
	}
	else if (item.type == "image")
	{
		auto image = std::make_shared<ImageComponent>(mWindow);
		image->setMaxSize(Renderer::getScreenWidth() * 0.5f, Renderer::getScreenHeight() * 0.25f);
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
					Scripting::publishEvent("panel-change", { mId, id, value });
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
	if (!validValue(next) || (next.type == "image" && !isLocalImage(next.value)))
		return false;
	it->second.spec = next;
	mUpdating = true;
	updateRow(it->second);
	mUpdating = false;
	layout();
	return true;
}

bool GuiExternalPanel::input(InputConfig* config, Input input)
{
	if (config->isMappedTo(BUTTON_BACK, input) && input.value != 0)
	{
		delete this;
		return true;
	}
	return GuiComponent::input(config, input);
}

std::vector<HelpPrompt> GuiExternalPanel::getHelpPrompts()
{
	auto prompts = mMenu.getHelpPrompts();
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

std::string GuiExternalPanel::open(Window* window, const ExternalPanelDefinition& definition)
{
	if (GuiComponent::isLaunchTransitionRunning || window->peekGui() == nullptr)
		return "frontend-not-ready";
	if (find(window, definition.id) != nullptr)
		return "panel-exists";
	if (sPanels.size() >= 4)
		return "panel-limit";
	for (const auto& item : definition.items)
		if (item.type == "image" && !isLocalImage(item.value))
			return "invalid-image";
	auto panel = new GuiExternalPanel(window, definition);
	sPanels.push_back(panel);
	window->cancelScreenSaver();
	window->pushGui(panel);
	Scripting::publishEvent("panel-opened", { definition.id });
	return "";
}

std::string GuiExternalPanel::patch(Window* window, const std::string& id, const ExternalPanelPatch& patch)
{
	auto panel = find(window, id);
	if (panel == nullptr)
		return "panel-not-found";
	if (window->peekGui() != panel || GuiComponent::isLaunchTransitionRunning)
		return "panel-not-active";
	if (!panel->applyPatch(patch))
		return "invalid-patch";
	Scripting::publishEvent("panel-updated", { id, patch.component });
	return "";
}

std::string GuiExternalPanel::close(Window* window, const std::string& id)
{
	auto panel = find(window, id);
	if (panel == nullptr)
		return "panel-not-found";
	if (window->peekGui() != panel)
		return "panel-not-active";
	delete panel;
	return "";
}
