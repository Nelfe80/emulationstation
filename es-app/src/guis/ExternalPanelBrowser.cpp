#include "guis/ExternalPanelBrowser.h"

#include "components/ImageComponent.h"
#include "components/TextComponent.h"
#include "renderers/Renderer.h"
#include "utils/StringUtil.h"
#include <algorithm>

ExternalPanelBrowser::ExternalPanelBrowser(Window* window, const std::string& title, const Notify& notify)
	: GuiComponent(window), mTitle(title), mNotify(notify)
{
}

void ExternalPanelBrowser::replace(const ExternalPanelNode& view, const std::string& focusId)
{
	ExternalPanelNavigation::replace(view, focusId);
	rebuild();
}

bool ExternalPanelBrowser::back()
{
	if (!ExternalPanelNavigation::back())
		return false;
	rebuild();
	return true;
}

bool ExternalPanelBrowser::navigate(InputConfig* config, Input input)
{
	if (!input.value)
		return false;
	bool handled = false;
	std::string action;
	if (config->isMappedLike("left", input))
		handled = move(-1, 0);
	else if (config->isMappedLike("right", input))
		handled = move(1, 0);
	else if (config->isMappedLike("up", input))
		handled = move(0, -1);
	else if (config->isMappedLike("down", input))
		handled = move(0, 1);
	else if (config->isMappedTo("pageup", input))
		handled = page(-1);
	else if (config->isMappedTo("pagedown", input))
		handled = page(1);
	else if (config->isMappedTo(BUTTON_OK, input))
		handled = activate(action);
	if (!action.empty())
		mNotify("panel-action", action);
	else if (handled)
		rebuild();
	return handled;
}

void ExternalPanelBrowser::onSizeChanged()
{
	rebuild();
}

void ExternalPanelBrowser::addText(const std::string& value, float x, float y, float w, float h,
								   const std::shared_ptr<Font>& font, unsigned int color, bool wrap, Alignment align)
{
	if (value.empty() || w <= 0 || h <= 0)
		return;
	auto text = std::make_shared<TextComponent>(mWindow, value, font, color, align);
	text->setMultiLine(wrap ? TextComponent::MULTILINE : TextComponent::SINGLELINE);
	text->setSize(w, h);
	text->setPosition(x, y);
	mVisuals.push_back(text);
}

void ExternalPanelBrowser::addImage(const std::string& path, float x, float y, float w, float h)
{
	if (path.empty() || w <= 0 || h <= 0)
		return;
	auto image = std::make_shared<ImageComponent>(mWindow);
	image->setMaxSize(w, h);
	image->setImage(path, false, image->getMaxSizeInfo(), true, false);
	image->setOrigin(.5f, .5f);
	image->setPosition(x + w / 2, y + h / 2);
	mVisuals.push_back(image);
}

std::shared_ptr<Font> ExternalPanelBrowser::panelFont(const std::shared_ptr<Font>& base, float minimumFraction) const
{
	const float extent = static_cast<float>(std::min(Renderer::getScreenHeight(), Renderer::getScreenWidth()));
	const int size = std::max(1, static_cast<int>(extent * minimumFraction));
	if (base->getSize() >= static_cast<int>(size * Renderer::ScreenSettings::menuFontScale()))
		return base;
	return Font::get(size, base->getPath(), true);
}

void ExternalPanelBrowser::drawTable(float x, float y, float w, float h, float line)
{
	if (drawStructuredTable(x, y, w, h, line)) return;
	auto theme = ThemeData::getMenuTheme();
	const auto body = panelFont(theme->Text.font, .026f);
	const auto small = panelFont(theme->TextSmall.font, .019f);
	const auto group = panelFont(theme->Group.font, .019f);
	const float pad = line * .24f;

	// Share measured column widths across the whole list so the table does not jump when it scrolls.
	std::vector<float> widths;
	auto measure = [&](const std::vector<std::string>& cells, const std::shared_ptr<Font>& font) {
		if (cells.size() > widths.size()) widths.resize(cells.size());
		for (size_t i = 0; i < cells.size(); ++i)
			widths[i] = std::max(widths[i], std::min(w * .43f, font->sizeText(cells[i]).x() + 2 * pad));
	};
	measure(mContent->cells, small);
	for (const auto& entry : mRows) measure(entry.node->cells, body);
	float used = 0;
	for (auto width : widths) used += width;
	const float scale = used > w * .63f ? w * .63f / used : 1.f;
	const float nameWidth = w - used * scale;
	auto values = [&](const std::vector<std::string>& cells, float top, const std::shared_ptr<Font>& font, unsigned int color) {
		float left = x + nameWidth;
		for (size_t i = 0; i < cells.size(); ++i)
		{
			float width = widths[i] * scale;
			addText(cells[i], left + pad * .5f, top, width - pad, line, font, color, false, ALIGN_CENTER);
			left += width;
		}
	};
	if (!mContent->cells.empty())
	{
		values(mContent->cells, y, small, theme->Group.color);
		y += line;
		h -= line;
	}
	const bool detail = mContent->type == "detail";
	const float rowHeight = detail ? 3 * line : line;
	const int capacity = std::max(0, static_cast<int>(h / rowHeight));
	if (!capacity) return;
	const float firstY = y;
	int screenRow = 0;
	for (int i : visibleRows(capacity))
	{
		y = firstY + screenRow++ * rowHeight;
		const auto& entry = mRows[i];
		const auto& node = *entry.node;
		bool cursor = i == mCursor && mTabFocus.empty();
		bool enabled = node.enabled && (!entry.group || entry.group->enabled);
		auto color = cursor ? theme->Text.selectedColor : theme->Text.color;
		if (!enabled) color = (color & 0xFFFFFF00) | 0x78;
		if (cursor) mBoxes.push_back({x, y, w, rowHeight, theme->Text.selectorColor});
		if (node.pinned) mBoxes.push_back({x, y, w, 1.0f, theme->Text.selectorColor});
		if (node.type == "group")
		{
			mBoxes.push_back({x, y, w, line, theme->Group.backgroundColor});
			addText(Utils::String::toUpper(node.label), x + pad, y, w - 2 * pad, line, group, theme->Group.color);
			continue;
		}
		float inset = pad;
		if (!node.image.empty())
		{
			const float img = std::min(line, nameWidth * .35f);
			addImage(node.image, x + inset, y, img, img);
			inset += img + pad * .5f;
		}
		if (detail)
		{
			addText(node.label, x + inset, y, w - inset - pad, line, body, color);
			std::string value;
			for (const auto& cell : node.cells)
				value += (value.empty() ? "" : "  ") + cell;
			addText(value, x + inset, y + line, w - inset - pad, 2 * line, small, color, true);
		}
		else
		{
			addText(Utils::String::toUpper(node.label), x + inset, y, nameWidth - inset, line, body, color);
			values(node.cells, y, body, color);
		}
	}
}

void ExternalPanelBrowser::drawCards(float x, float y, float w, float h, float line)
{
	if (drawStructuredCards(x, y, w, h, line)) return;
	auto theme = ThemeData::getMenuTheme();
	const auto body = panelFont(theme->Text.font, .026f);
	const auto small = panelFont(theme->TextSmall.font, .019f);
	const bool carousel = mContent->type == "carousel";
	const int columns = carousel ? 1 : mContent->columns;
	const int rows = carousel ? 1 : std::max(1, static_cast<int>(h / (line * 4)));
	const int first = std::max(0, mCursor / columns - rows + 1) * columns;
	float cellW = w / columns, cellH = h / rows, pad = line * .14f;
	for (int i = first; i < std::min(first + rows * columns, static_cast<int>(mRows.size())); ++i)
	{
		const auto& node = *mRows[i].node;
		float left = x + ((i - first) % columns) * cellW, top = y + ((i - first) / columns) * cellH;
		bool cursor = i == mCursor && mTabFocus.empty();
		auto color = cursor ? theme->Text.selectedColor : theme->Text.color;
		if (!node.enabled)
			color = (color & 0xFFFFFF00) | 0x78;
		if (cursor)
			mBoxes.push_back({left, top, cellW - pad, cellH - pad, theme->Text.selectorColor});
		const float width = cellW - 3 * pad;
		float labelY = top + pad;
		if (!node.image.empty())
		{
			const float imageH = std::max(0.0f, cellH - line * (1 + std::min<size_t>(2, node.cells.size())) - 3 * pad);
			addImage(node.image, left + pad, top + pad, width, imageH);
			labelY += imageH;
		}
		addText(node.label, left + pad, labelY, width, line, body, color, false, ALIGN_CENTER);
		for (const auto& cell : node.cells)
		{
			labelY += line;
			if (labelY + line > top + cellH)
				break;
			addText(cell, left + pad, labelY, width, line, small, color, false, ALIGN_CENTER);
		}
	}
}

void ExternalPanelBrowser::drawTabs(const ExternalPanelNode& tabs, float y, float height)
{
	if (tabs.children.empty()) return;
	auto theme = ThemeData::getMenuTheme();
	const auto font = panelFont(theme->Text.font, .026f);
	const float width = mSize.x(), pad = height * .4f;
	size_t current = 0;
	std::vector<float> widths;
	std::vector<std::string> labels;
	for (size_t i = 0; i < tabs.children.size(); ++i)
	{
		if (tabs.children[i].id == mSelections[tabs.id]) current = i;
		labels.push_back(Utils::String::toUpper(tabs.children[i].label));
		widths.push_back(std::min(width, font->sizeText(labels.back()).x() + 2 * pad));
	}
	const auto range = visibleTabs(widths, current, width);
	float used = 0;
	for (size_t i = range.first; i < range.second; ++i) used += widths[i];
	float x = range.first == 0 ? 0 : (width - used) * (range.second == widths.size() ? 1.f : .5f);
	float activeX = x;
	for (size_t i = range.first; i < range.second; ++i)
	{
		const auto& tab = tabs.children[i];
		if (i == current) activeX = x;
		bool active = i == current && tab.enabled;
		if (active) mBoxes.push_back({x, y, widths[i], height, theme->Text.selectorColor});
		auto color = active ? theme->Text.selectedColor : theme->Text.color;
		if (!tab.enabled) color = (color & 0xFFFFFF00) | 0x78;
		addText(labels[i], x + pad * .5f, y, widths[i] - pad, height, font, color, false, ALIGN_CENTER);
		x += widths[i];
	}
	const float rule = std::max(1.f, height * .055f);
	mBoxes.push_back({0, y + height - rule, width, rule, theme->Text.selectorColor});
	if (mTabFocus == tabs.id)
	{
		mBoxes.push_back({activeX, y + height - 2 * rule, widths[current], rule, theme->Text.selectedColor});
	}
}

void ExternalPanelBrowser::rebuild()
{
	mVisuals.clear();
	mBoxes.clear();
	if (mSize.x() <= 0 || mSize.y() <= 0 || mRoot.id.empty())
		return;
	auto theme = ThemeData::getMenuTheme();
	const auto title = panelFont(theme->Title.font, .039f);
	const auto body = panelFont(theme->Text.font, .026f);
	const auto small = panelFont(theme->TextSmall.font, .019f);
	const float line = body->getHeight(1.22f), pad = std::min(mSize.x() * .035f, line * .48f);
	const float width = mSize.x();
	const float titleHeight = title->getHeight(1.5f);
	// Match the Carbon heading and tab bands at their screen-relative anchors.
	// A large user-selected menu font may require more space under the title.
	const float screenH = Renderer::getScreenHeight();
	const float titleCenter = std::min(mSize.y() * .12f, screenH * .0637f);
	float y = std::max(0.f, titleCenter - titleHeight * .5f);
	addText(Utils::String::toUpper(mTitle), pad, y, width - 2 * pad, titleHeight, title, theme->Title.color, false, ALIGN_CENTER);
	y = std::max(y + titleHeight, std::min(mSize.y() * .20f, screenH * .1025f));
	const bool sessionHeader = mContent && !mContent->label.empty() && !mTabs.empty() &&
		(mContent->visual.kind == "session" || (!mRows.empty() && mRows.front().node->visual.kind == "identity"));
	if (sessionHeader)
	{
		const float bandHeight = line * 1.8f;
		const float inset = pad * .65f;
		auto background = theme->Background.centerColor;
		mBoxes.push_back({inset, y, width - 2 * inset, bandHeight * .83f, ((background >> 1) & 0x7f7f7f00) | 0xff});
		const auto& session = mContent->visual;
		const float faceHeight = bandHeight * .83f;
		float left = 2 * inset, right = width - left;
		if (!session.prefix.empty())
		{
			const float badgeWidth = std::min(width * .28f, small->sizeText(session.prefix).x() + 2 * inset);
			const float badgeHeight = std::min(faceHeight, line * .85f);
			mBoxes.push_back({left, y + (faceHeight - badgeHeight) * .5f, badgeWidth, badgeHeight, theme->Text.color | 0xff});
			addText(session.prefix, left, y, badgeWidth, faceHeight, small, background | 0xff, false, ALIGN_CENTER);
			left += badgeWidth + inset;
		}
		if (!session.value.empty())
		{
			const float countWidth = std::min(width * .24f, body->sizeText(session.value).x() + inset);
			addText(session.value, right - countWidth, y, countWidth, faceHeight, body, theme->Text.color, false, ALIGN_RIGHT);
			right -= countWidth + inset;
		}
		const bool hasParts = !session.prefix.empty() || !session.value.empty() || !session.caption.empty();
		addText(hasParts ? session.caption : mContent->label, left, y, right - left, faceHeight, small, theme->Text.color);
		y += bandHeight;
	}
	const float tabHeight = body->getHeight(1.60f);
	for (const auto* tabs : mTabs)
	{
		drawTabs(*tabs, y, tabHeight);
		y += tabHeight;
	}
	if (!mContent) return;
	// Put game/player context with the detail footer. The ranking and clock
	// sections then start directly below the tabs, as in their Carbon windows.
	const bool footerLabel = !mContent->label.empty() && !mRows.empty() &&
		(mRows.front().node->visual.kind == "ranked" || mRows.front().node->visual.kind == "metrics");
	if (!mContent->label.empty() && !sessionHeader && !footerLabel)
	{
		addText(mContent->label, pad, y, width - 2 * pad, line, small, theme->TextSmall.color);
		y += line;
	}
	if (mContent->visual.kind == "options")
		y += drawOptions(0, y, width, line);
	float h = mSize.y() - pad - y;
	if (h < line) return;
	if (footerLabel)
	{
		h -= line;
		addText(mContent->label, pad, y + h, width - 2 * pad, line, small, theme->Text.color);
		if (h < line) return;
	}
	if (mCursor >= 0 && h >= line * 4)
	{
		const auto& description = mRows[mCursor].node->description;
		if (!description.empty())
		{
			const float textHeight = small->sizeWrappedText(description, width - 2 * pad).y();
			const float previewHeight = std::min(h * .35f, std::max(line, textHeight + .6f * pad));
			h -= previewHeight;
			mBoxes.push_back({pad, y + h, width - 2 * pad, 1.f, theme->Text.separatorColor});
			addText(description, pad, y + h + pad * .3f, width - 2 * pad, previewHeight - pad * .3f, small, theme->Text.color, true);
		}
	}
	if (mContent->type == "grid" || mContent->type == "carousel")
		drawCards(pad, y, width - 2 * pad, h, line);
	else
		drawTable(0, y, width, h, line);
}

void ExternalPanelBrowser::render(const Transform4x4f& parentTrans)
{
	auto trans = parentTrans * getTransform();
	Renderer::setMatrix(trans);
	Renderer::drawRect(0, 0, mSize.x(), mSize.y(), ThemeData::getMenuTheme()->Background.centerColor | 0xFF);
	auto pos = trans.translation();
	Renderer::pushClipRect(static_cast<int>(pos.x()), static_cast<int>(pos.y()), static_cast<int>(mSize.x()),
						   static_cast<int>(mSize.y()));
	for (const auto& box : mBoxes)
		Renderer::drawRect(box.x, box.y, box.width, box.height, box.color);
	for (const auto& visual : mVisuals)
		visual->render(trans);
	Renderer::popClipRect();
}

#include "guis/ExternalPanelStructured.inl"
