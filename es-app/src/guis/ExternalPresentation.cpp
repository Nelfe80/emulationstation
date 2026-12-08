#include "guis/ExternalPresentation.h"

#include "ThemeData.h"
#include "components/ImageComponent.h"
#include "components/TextComponent.h"
#include "guis/ExternalPanelView.h"
#include "renderers/Renderer.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace
{
	using Type = ExternalPresentationElement::Type;
	using ExternalPanelSchema::fields;
	using ExternalPanelSchema::stringField;

	bool fraction(const rapidjson::Value& object, const char* key, float& value)
	{
		if (!object.HasMember(key) || !object[key].IsNumber()) return false;
		const auto number = object[key].GetDouble();
		if (!std::isfinite(number) || number < 0 || number > 1) return false;
		value = static_cast<float>(number);
		return true;
	}

	bool duration(const rapidjson::Value& object, const char* key, int maxMs, int& value)
	{
		if (!object.HasMember(key)) return true;
		if (!object[key].IsUint() || object[key].GetUint() > static_cast<unsigned>(maxMs)) return false;
		value = object[key].GetInt();
		return true;
	}

	bool readColor(const rapidjson::Value& object, const char* key, unsigned int& value)
	{
		if (!object.HasMember(key)) return true;
		std::string digits;
		if (!stringField(object, key, digits, 8) || digits.size() != 8 ||
			digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
		value = static_cast<unsigned int>(std::stoul(digits, nullptr, 16));
		return true;
	}

	bool element(const rapidjson::Value& obj, ExternalPresentationElement& result)
	{
		std::string type;
		if (!obj.IsObject() || !stringField(obj, "id", result.id, 80, true) || !ExternalPanelSchema::idValid(result.id) ||
			!stringField(obj, "type", type, 8, true) ||
			!fraction(obj, "x", result.x) || !fraction(obj, "y", result.y) ||
			!fraction(obj, "w", result.w) || !fraction(obj, "h", result.h) ||
			result.w <= 0 || result.h <= 0 || result.x + result.w > 1.000001f || result.y + result.h > 1.000001f)
			return false;
		if (type == "rect")
			return fields(obj, {"id","type","x","y","w","h","color"}) && readColor(obj, "color", result.color);
		if (type == "image")
		{
			result.type = Type::Image;
			return fields(obj, {"id","type","x","y","w","h","path"}) && stringField(obj, "path", result.path, 2048, true);
		}
		if (type == "gauge")
		{
			result.type = Type::Gauge;
			return fields(obj, {"id","type","x","y","w","h","value","color","trackColor","animateMs"}) &&
				fraction(obj, "value", result.value) && readColor(obj, "color", result.color) &&
				readColor(obj, "trackColor", result.trackColor) && duration(obj, "animateMs", 5000, result.animateMs);
		}
		if (type != "text") return false;
		result.type = Type::Text;
		std::string align = "left";
		if (!fields(obj, {"id","type","x","y","w","h","text","color","align","fontSize","fontRole"}) ||
			!obj.HasMember("text") || !stringField(obj, "text", result.text, 2048) ||
			!readColor(obj, "color", result.color) || !stringField(obj, "align", align, 6) ||
			(obj.HasMember("fontSize") && (!fraction(obj, "fontSize", result.fontSize) || result.fontSize <= 0 || result.fontSize > 0.25f)))
			return false;
		if (obj.HasMember("fontRole"))
		{
			std::string role;
			if (!stringField(obj, "fontRole", role, 5, true)) return false;
			if (role == "title") result.fontRole = ExternalPresentationElement::FontRole::Title;
			else if (role == "body") result.fontRole = ExternalPresentationElement::FontRole::Body;
			else return false;
		}
		if (align == "center") result.align = ALIGN_CENTER;
		else if (align == "right") result.align = ALIGN_RIGHT;
		else if (align != "left") return false;
		return true;
	}

	float progress(std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point now, int durationMs)
	{
		if (durationMs <= 0) return 1.f;
		return std::min(1.f, std::chrono::duration<float, std::milli>(now - start).count() / durationMs);
	}

	unsigned int fadeColor(unsigned int color, float opacity)
	{
		return (color & 0xFFFFFF00u) | static_cast<unsigned int>((color & 255u) * opacity);
	}
}

bool readExternalPresentation(const rapidjson::Value& object, ExternalPresentationLayout& layout)
{
	ExternalPresentationLayout next;
	if (!fields(object, {"elements","fadeMs"}) || !duration(object, "fadeMs", 2000, next.fadeMs) ||
		!object.HasMember("elements") || !object["elements"].IsArray() || object["elements"].Size() > 64)
		return false;
	std::set<std::string> ids;
	for (const auto& item : object["elements"].GetArray())
	{
		ExternalPresentationElement spec;
		if (!element(item, spec) || !ids.insert(spec.id).second) return false;
		next.elements.push_back(std::move(spec));
	}
	layout = std::move(next);
	return true;
}

bool validExternalImagePath(const std::string& path)
{
	if (path.empty()) return true;
	if (path.find("://") != std::string::npos || path.find("//") == 0 || path.find("\\\\") == 0 ||
		!Utils::FileSystem::isAbsolute(path)) return false;
	auto ext = Utils::String::toLower(Utils::FileSystem::getExtension(path));
	return (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".gif") &&
		Utils::FileSystem::isRegularFile(path) && Utils::FileSystem::getFileSize(path) <= 8 * 1024 * 1024;
}

bool validExternalPresentationImages(const ExternalPresentationLayout& layout)
{
	return std::all_of(layout.elements.begin(), layout.elements.end(), [](const ExternalPresentationElement& el) {
		return el.type != Type::Image || validExternalImagePath(el.path);
	});
}

ExternalPresentation::ExternalPresentation(Window* window, const ExternalPresentationLayout& layout)
	: GuiComponent(window), mOpened(Clock::now()), mFadeMs(layout.fadeMs)
{
	setSize(static_cast<float>(Renderer::getScreenWidth()), static_cast<float>(Renderer::getScreenHeight()));
	replace(layout);
}

float ExternalPresentation::Visual::gaugeAt(Clock::time_point now) const
{
	float t = progress(changed, now, element.animateMs);
	return previousValue + t * (element.value - previousValue);
}

void ExternalPresentation::replace(const ExternalPresentationLayout& layout)
{
	std::vector<Visual> next;
	auto now = Clock::now();
	for (const auto& spec : layout.elements)
	{
		Visual visual{spec, nullptr, spec.value, now};
		auto old = std::find_if(mVisuals.begin(), mVisuals.end(), [&](const Visual& other) {
			return other.element.id == spec.id && other.element.type == spec.type;
		});
		if (old != mVisuals.end())
		{
			auto& prev = old->element;
			if (spec.type == Type::Gauge)
			{
				visual.previousValue = old->gaugeAt(now);
				if (prev.value == spec.value && prev.animateMs == spec.animateMs)
				{
					visual.previousValue = old->previousValue;
					visual.changed = old->changed;
				}
			}
			if (prev.x == spec.x && prev.y == spec.y && prev.w == spec.w && prev.h == spec.h &&
				prev.text == spec.text && prev.path == spec.path && prev.color == spec.color &&
				prev.align == spec.align && prev.fontSize == spec.fontSize && prev.fontRole == spec.fontRole)
				visual.component = old->component;
		}
		if (!visual.component) buildComponent(visual);
		next.push_back(std::move(visual));
	}
	mVisuals.swap(next);
}

void ExternalPresentation::buildComponent(Visual& visual)
{
	const auto& e = visual.element;
	const float x = e.x * mSize.x(), y = e.y * mSize.y(), w = e.w * mSize.x(), h = e.h * mSize.y();
	if (e.type == Type::Text)
	{
		const int size = std::max(1, static_cast<int>(e.fontSize * mSize.y()));
		std::shared_ptr<Font> menuFont;
		if (e.fontRole != ExternalPresentationElement::FontRole::Default)
		{
			const auto& menu = ThemeData::getMenuTheme();
			if (menu)
				menuFont = e.fontRole == ExternalPresentationElement::FontRole::Title ? menu->Title.font : menu->Text.font;
		}
		auto font = menuFont ? Font::get(size, menuFont->getPath()) : Font::get(size);
		auto text = std::make_shared<TextComponent>(mWindow, e.text, font, e.color, e.align);
		text->setSize(w, h);
		text->setPosition(x, y);
		visual.component = text;
	}
	else if (e.type == Type::Image)
	{
		// The first settled frame of a scene acknowledges presentation of its portraits too.
		auto image = std::make_shared<ImageComponent>(mWindow, true);
		image->setMaxSize(w, h);
		image->setOrigin(.5f, .5f);
		image->setPosition(x + w / 2, y + h / 2);
		image->setImage(e.path, false, image->getMaxSizeInfo(), true, false);
		visual.component = image;
	}
}

void ExternalPresentation::onSizeChanged()
{
	for (auto& visual : mVisuals)
		buildComponent(visual);
}

bool ExternalPresentation::animating() const
{
	auto now = Clock::now();
	if (progress(mOpened, now, mFadeMs) < 1) return true;
	return std::any_of(mVisuals.begin(), mVisuals.end(), [&](const Visual& v) {
		return v.element.type == Type::Gauge && v.previousValue != v.element.value && progress(v.changed, now, v.element.animateMs) < 1;
	});
}

void ExternalPresentation::render(const Transform4x4f& parentTrans)
{
	const auto transform = parentTrans * getTransform();
	const auto now = Clock::now();
	const float opacity = (getOpacity() / 255.f) * progress(mOpened, now, mFadeMs);
	for (auto& visual : mVisuals)
	{
		if (visual.component)
		{
			visual.component->setOpacity(static_cast<unsigned char>(255 * opacity));
			visual.component->render(transform);
			continue;
		}
		const auto& e = visual.element;
		const float x = e.x * mSize.x(), y = e.y * mSize.y(), w = e.w * mSize.x(), h = e.h * mSize.y();
		Renderer::setMatrix(transform);
		if (e.type == Type::Gauge)
		{
			Renderer::drawRect(x, y, w, h, fadeColor(e.trackColor, opacity));
			Renderer::drawRect(x, y, w * visual.gaugeAt(now), h, fadeColor(e.color, opacity));
		}
		else if (e.type == Type::Rect)
			Renderer::drawRect(x, y, w, h, fadeColor(e.color, opacity));
	}
}
