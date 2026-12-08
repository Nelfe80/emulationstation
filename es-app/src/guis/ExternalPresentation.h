#pragma once

#include "GuiComponent.h"
#include "resources/Font.h"
#include <rapidjson/document.h>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

// Coordinates and font size are fractions of the presentation's width/height.
// Order in the element array determines paint order.
struct ExternalPresentationElement
{
	enum class Type { Rect, Text, Image, Gauge };
	enum class FontRole { Default, Title, Body };
	Type type = Type::Rect;
	FontRole fontRole = FontRole::Default;
	std::string id, text, path;
	float x = 0, y = 0, w = 0, h = 0;
	unsigned int color = 0xFFFFFFFF, trackColor = 0x404040FF;
	Alignment align = ALIGN_LEFT;
	float fontSize = 0.035f, value = 0;
	int animateMs = 0;
};

struct ExternalPresentationLayout
{
	int fadeMs = 0;
	std::vector<ExternalPresentationElement> elements;
};

bool readExternalPresentation(const rapidjson::Value& object, ExternalPresentationLayout& layout);
bool validExternalImagePath(const std::string& path);
bool validExternalPresentationImages(const ExternalPresentationLayout& layout);

class ExternalPresentation : public GuiComponent
{
public:
	ExternalPresentation(Window* window, const ExternalPresentationLayout& layout);
	void replace(const ExternalPresentationLayout& layout);
	void render(const Transform4x4f& parentTrans) override;
	void onSizeChanged() override;
	bool animating() const;

private:
	using Clock = std::chrono::steady_clock;
	struct Visual
	{
		ExternalPresentationElement element;
		std::shared_ptr<GuiComponent> component;
		float previousValue = 0;
		Clock::time_point changed;
		float gaugeAt(Clock::time_point now) const;
	};
	void buildComponent(Visual& visual);
	std::vector<Visual> mVisuals;
	Clock::time_point mOpened;
	int mFadeMs;
};
