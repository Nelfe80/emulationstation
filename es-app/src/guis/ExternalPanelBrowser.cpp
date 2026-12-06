#include "guis/ExternalPanelBrowser.h"

#include "components/ImageComponent.h"
#include "components/TextComponent.h"
#include "renderers/Renderer.h"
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
								   const std::shared_ptr<Font>& font, unsigned int color, bool wrap)
{
	if (value.empty() || w <= 0 || h <= 0)
		return;
	auto text = std::make_shared<TextComponent>(mWindow, value, font, color);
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

void ExternalPanelBrowser::drawTable(float x, float y, float w, float h, float line)
{
	auto theme = ThemeData::getMenuTheme();
	// The label is the fixed leading column. A shared count aligns every data cell with its header.
	size_t count = mContent->cells.size();
	for (const auto& entry : mRows)
		count = std::max(count, entry.node->cells.size());
	const float column = w / (1 + count);
	if (!mContent->cells.empty())
	{
		for (size_t i = 0; i < mContent->cells.size(); ++i)
			addText(mContent->cells[i], x + (i + 1) * column, y, column, line, theme->TextSmall.font, theme->TextSmall.color);
		y += line;
		h -= line;
	}
	const bool detail = mContent->type == "detail";
	const float rowHeight = detail ? 3 * line : line;
	const int capacity = std::max(1, static_cast<int>(h / rowHeight));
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
		if (!enabled)
			color = (color & 0xFFFFFF00) | 0x78;
		if (cursor)
			mBoxes.push_back({x, y, w, rowHeight, theme->Text.selectorColor});
		if (node.pinned)
			mBoxes.push_back({x, y, w, 1.0f, theme->Text.selectorColor});
		float padding = line * .15f;
		if (node.type == "group")
		{
			mBoxes.push_back({x, y, w, line, theme->Group.backgroundColor});
			addText(node.label, x + padding, y, w - padding, line, theme->Group.font, theme->Group.color);
			continue;
		}
		if (!node.image.empty())
		{
			const float img = std::min(line, column * .35f);
			addImage(node.image, x + padding, y, img, img);
			padding += img;
		}
		if (detail)
		{
			addText(node.label, x + padding, y, w - padding, line, theme->Text.font, color);
			std::string value;
			for (const auto& cell : node.cells)
				value += (value.empty() ? "" : "  ") + cell;
			addText(value, x + padding, y + line, w - padding, 2 * line, theme->TextSmall.font, color, true);
		}
		else
		{
			addText(node.label, x + padding, y, column - padding, line, theme->Text.font, color);
			for (size_t j = 0; j < node.cells.size(); ++j)
				addText(node.cells[j], x + (j + 1) * column, y, column, line, theme->TextSmall.font, color);
		}
	}
}

void ExternalPanelBrowser::drawCards(float x, float y, float w, float h, float line)
{
	auto theme = ThemeData::getMenuTheme();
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
		addText(node.label, left + pad, labelY, width, line, theme->Text.font, color);
		for (const auto& cell : node.cells)
		{
			labelY += line;
			if (labelY + line > top + cellH)
				break;
			addText(cell, left + pad, labelY, width, line, theme->TextSmall.font, color);
		}
	}
}

void ExternalPanelBrowser::rebuild()
{
	mVisuals.clear();
	mBoxes.clear();
	if (mSize.x() <= 0 || mSize.y() <= 0 || mRoot.id.empty())
		return;
	auto theme = ThemeData::getMenuTheme();
	float line = theme->Text.font->getHeight() * 1.25f;
	float pad = std::min(mSize.x() * .04f, line * .5f), w = mSize.x() - 2 * pad;
	float y = pad;
	addText(mTitle, pad, y, w, line, theme->Title.font, theme->Title.color);
	y += line * 1.25f;
	for (const ExternalPanelNode* tabs : mTabs)
	{
		if (tabs->children.empty())
			continue;
		int current = 0;
		for (size_t i = 0; i < tabs->children.size(); ++i)
			if (tabs->children[i].id == mSelections[tabs->id])
				current = static_cast<int>(i);
		int visible = std::max(1, std::min(static_cast<int>(tabs->children.size()), static_cast<int>(w / (line * 2.5f))));
		int first = std::max(0, current - visible + 1);
		float width = w / visible;
		for (int i = first; i < first + visible; ++i)
		{
			float left = pad + (i - first) * width;
			auto color = theme->Text.color;
			if (i == current && tabs->children[i].enabled)
			{
				bool focused = mTabFocus == tabs->id;
				mBoxes.push_back({left, focused ? y : y + line - 2, width, focused ? line : 2, theme->Text.selectorColor});
				if (focused)
					color = theme->Text.selectedColor;
			}
			if (!tabs->children[i].enabled)
				color = (color & 0xFFFFFF00) | 0x78;
			addText(tabs->children[i].label, left + 2, y, width - 4, line, theme->TextSmall.font, color);
		}
		y += line;
	}
	if (!mContent)
		return;
	if (!mContent->label.empty())
	{
		addText(mContent->label, pad, y, w, line, theme->TextSmall.font, theme->TextSmall.color);
		y += line;
	}
	float h = mSize.y() - pad - y;
	if (h < line)
		return;
	if (mCursor >= 0 && h >= line * 4)
	{
		const auto& description = mRows[mCursor].node->description;
		if (!description.empty())
		{
			const float previewHeight = std::min(h * 0.35f, line * 6.0f);
			h -= previewHeight;
			mBoxes.push_back({pad, y + h, w, 1.0f, theme->Text.selectorColor});
			addText(description, pad, y + h + line * 0.15f, w, previewHeight - line * 0.15f, theme->TextSmall.font,
					theme->TextSmall.color, true);
		}
	}
	if (mContent->type == "grid" || mContent->type == "carousel")
		drawCards(pad, y, w, h, line);
	else
		drawTable(pad, y, w, h, line);
}

void ExternalPanelBrowser::render(const Transform4x4f& parentTrans)
{
	auto trans = parentTrans * getTransform();
	Renderer::setMatrix(trans);
	Renderer::drawRect(0, 0, mSize.x(), mSize.y(), ThemeData::getMenuTheme()->Background.centerColor);
	auto pos = trans.translation();
	Renderer::pushClipRect(static_cast<int>(pos.x()), static_cast<int>(pos.y()), static_cast<int>(mSize.x()),
						   static_cast<int>(mSize.y()));
	for (const auto& box : mBoxes)
		Renderer::drawRect(box.x, box.y, box.width, box.height, box.color);
	for (const auto& visual : mVisuals)
		visual->render(trans);
	Renderer::popClipRect();
}
