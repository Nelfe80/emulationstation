#pragma once

#include "GuiComponent.h"
#include "resources/Font.h"
#include "guis/ExternalPanelNavigation.h"
#include <functional>
#include <map>
#include <memory>
#include <vector>


class ExternalPanelBrowser : public GuiComponent, private ExternalPanelNavigation
{
  public:
	using Notify = std::function<void(const std::string&, const std::string&)>;
	ExternalPanelBrowser(Window* window, const std::string& title, const Notify& notify);
	void replace(const ExternalPanelNode& view, const std::string& focusId);
	using ExternalPanelNavigation::canYieldToMenu;
	using ExternalPanelNavigation::focusPath;
	using ExternalPanelNavigation::nested;
	bool navigate(InputConfig* config, Input input);
	bool back();
	void onSizeChanged() override;
	void render(const Transform4x4f& parentTrans) override;

  private:
	struct Box
	{
		float x, y, width, height;
		unsigned int color;
	};

	void rebuild();
	void addText(const std::string& value, float x, float y, float w, float h, const std::shared_ptr<Font>& font,
				 unsigned int color, bool wrap = false, Alignment align = ALIGN_LEFT);
	void addImage(const std::string& path, float x, float y, float w, float h);
	std::shared_ptr<Font> panelFont(const std::shared_ptr<Font>& base, float minimumFraction) const;
	void drawTabs(const ExternalPanelNode& tabs, float y, float height);
	float drawOptions(float x, float y, float w, float line);
	bool drawStructuredTable(float x, float y, float w, float h, float line);
	bool drawStructuredCards(float x, float y, float w, float h, float line);
	void drawTable(float x, float y, float w, float h, float line);
	void drawCards(float x, float y, float w, float h, float line);

	std::string mTitle;
	Notify mNotify;
	std::vector<Box> mBoxes;
	std::vector<std::shared_ptr<GuiComponent>> mVisuals;
};
