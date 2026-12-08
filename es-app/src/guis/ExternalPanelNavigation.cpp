#include "ExternalPanelNavigation.h"
#include <cstdlib>

namespace
{
using Node = ExternalPanelNode;

const Node* selectedTab(const Node& tabs, const std::string& id)
{
	const Node* first = nullptr;
	for (const auto& tab : tabs.children)
	{
		if (!tab.enabled)
			continue;
		if (tab.id == id)
			return &tab;
		if (!first)
			first = &tab;
	}
	return first;
}

void collectIds(const Node& node, std::set<std::string>& ids)
{
	ids.insert(node.id);
	for (const auto& child : node.children)
		collectIds(child, ids);
}
} // namespace

void ExternalPanelNavigation::replace(const Node& view, const std::string& focusId)
{
	// Save the stable target before replacing storage used by the visible rows.
	const std::string previous = mFocusPath.empty() ? "" : mFocusPath.back();
	mRoot = view;
	std::set<std::string> ids;
	collectIds(mRoot, ids);
	for (auto it = mSelections.begin(); it != mSelections.end();)
	{
		if (!ids.count(it->first) || !ids.count(it->second))
			it = mSelections.erase(it);
		else
			++it;
	}
	reconcile();
	const std::string desired = focusId.empty() ? previous : focusId;
	if (!desired.empty() && ids.count(desired) && (mFocusPath.empty() || mFocusPath.back() != desired))
	{
		mPages.clear();
		mTabFocus.clear();
		focus(mRoot, desired);
		reconcile();
	}
}

bool ExternalPanelNavigation::focus(const Node& node, const std::string& id)
{
	if (!node.enabled)
		return false;
	if (node.id == id)
	{
		if (node.type == "tabs")
			mTabFocus = node.id;
		return true;
	}
	for (const auto& child : node.children)
	{
		if (!focus(child, id))
			continue;
		if (node.type == "tabs")
		{
			mSelections[node.id] = child.id;
			if (id == child.id)
				mTabFocus = node.id;
		}
		else if (node.type == "list")
		{
			if (child.type != "group")
				mSelections[node.id] = child.id;
			else if (child.id != id)
				mSelections[node.id] = mSelections[child.id];
			else
			{
				for (const auto& row : child.children)
					if (row.enabled)
					{
						mSelections[node.id] = row.id;
						break;
					}
			}
		}
		else if (node.type == "group" || node.type == "grid" || node.type == "carousel" || node.type == "detail")
			mSelections[node.id] = child.id;
		else if (node.type == "row" || node.type == "card")
			mPages.insert(mPages.begin(), node.id);
		return true;
	}
	return false;
}

void ExternalPanelNavigation::reconcile()
{
	mFocusPath.clear();
	size_t depth = 0;
	const Node* current = &mRoot;
	for (;;)
	{
		mTabs.clear();
		mRows.clear();
		mCursor = -1;
		mContent = nullptr;
		while (current && current->type == "tabs")
		{
			mTabs.push_back(current);
			mFocusPath.push_back(current->id);
			auto tab = selectedTab(*current, mSelections[current->id]);
			if (!tab)
			{
				current = nullptr;
				break;
			}
			mSelections[current->id] = tab->id;
			mFocusPath.push_back(tab->id);
			current = tab->children.empty() ? nullptr : &tab->children.front();
		}
		if (!current)
			break;
		mContent = current;
		mFocusPath.push_back(current->id);
		for (const auto& child : current->children)
		{
			if (child.type == "group")
			{
				mRows.push_back({&child, nullptr});
				for (const auto& row : child.children)
					mRows.push_back({&row, &child});
			}
			else
				mRows.push_back({&child, nullptr});
		}
		const auto saved = mSelections[current->id];
		for (int i = 0; i < static_cast<int>(mRows.size()); ++i)
		{
			const auto& row = mRows[i];
			if (!row.selectable())
				continue;
			if (mCursor < 0 || row.node->id == saved)
				mCursor = i;
		}
		if (mCursor < 0)
			break;
		const auto& entry = mRows[mCursor];
		mSelections[current->id] = entry.node->id;
		if (entry.group)
			mFocusPath.push_back(entry.group->id);
		mFocusPath.push_back(entry.node->id);
		if (depth >= mPages.size() || mPages[depth] != entry.node->id || entry.node->children.empty())
			break;
		++depth;
		current = &entry.node->children.front();
	}
	mPages.resize(depth);
	if (!mTabFocus.empty())
	{
		auto tab = std::find_if(mTabs.begin(), mTabs.end(), [&](const Node* n) { return n->id == mTabFocus; });
		if (tab == mTabs.end())
			mTabFocus.clear();
		else
		{
			auto it = std::find(mFocusPath.begin(), mFocusPath.end(), mTabFocus);
			auto end = it + 1;
			if (end != mFocusPath.end())
				++end;
			mFocusPath.erase(end, mFocusPath.end());
		}
	}
}

void ExternalPanelNavigation::select(const Node& container, const Node& child)
{
	mSelections[container.id] = child.id;
	reconcile();
}

bool ExternalPanelNavigation::switchTab(int index, int delta)
{
	if (index < 0 || index >= static_cast<int>(mTabs.size()))
		return false;
	const auto& tabs = *mTabs[index];
	const auto& current = mSelections[tabs.id];
	auto it = std::find_if(tabs.children.begin(), tabs.children.end(), [&](const Node& tab) { return tab.id == current; });
	if (it == tabs.children.end())
		return false;
	int position = static_cast<int>(it - tabs.children.begin());
	for (position += delta; position >= 0 && position < static_cast<int>(tabs.children.size()); position += delta)
	{
		const auto& tab = tabs.children[position];
		if (!tab.enabled)
			continue;
		select(tabs, tab);
		return true;
	}
	return false;
}

bool ExternalPanelNavigation::move(int dx, int dy)
{
	auto strip = std::find_if(mTabs.begin(), mTabs.end(), [&](const Node* n) { return n->id == mTabFocus; });
	if (strip != mTabs.end())
	{
		int index = static_cast<int>(strip - mTabs.begin());
		if (dx)
			return switchTab(index, dx);
		if (dy < 0 && index > 0)
			mTabFocus = mTabs[index - 1]->id;
		else if (dy > 0)
			mTabFocus = index + 1 < static_cast<int>(mTabs.size()) ? mTabs[index + 1]->id : "";
		else
			return false;
		reconcile();
		return true;
	}
	if (mContent && mCursor >= 0)
	{
		const int size = static_cast<int>(mRows.size());
		int begin = 0, end = size, step = dy;
		if (mContent->type == "grid")
		{
			const int columns = mContent->columns;
			const int rowStart = mCursor / columns * columns;
			if (dy != 0)
			{
				// Short final rows and unavailable cards still have a reachable vertical neighbour.
				const int col = mCursor % columns;
				for (int row = rowStart + dy * columns; row >= 0 && row < size; row += dy * columns)
				{
					int best = -1;
					for (int pos = row; pos < std::min(row + columns, size); ++pos)
					{
						if (mRows[pos].selectable() && (best < 0 || std::abs(pos - row - col) < std::abs(best - row - col)))
							best = pos;
					}
					if (best >= 0)
					{
						select(*mContent, *mRows[best].node);
						return true;
					}
				}
			}
			begin = rowStart;
			end = std::min(rowStart + columns, size);
			step = dx;
		}
		else if (mContent->type == "carousel")
			step = dx;

		if (step != 0)
		{
			for (int next = mCursor + step; next >= begin && next < end; next += step)
			{
				if (mRows[next].selectable())
				{
					select(*mContent, *mRows[next].node);
					return true;
				}
			}
		}
	}
	if (dy < 0 && !mTabs.empty())
	{
		mTabFocus = mTabs.back()->id;
		reconcile();
		return true;
	}
	if (dx && mContent && mContent->type != "grid" && mContent->type != "carousel")
		return switchTab(static_cast<int>(mTabs.size()) - 1, dx);
	return false;
}

bool ExternalPanelNavigation::back()
{
	if (!mTabFocus.empty())
		mTabFocus.clear();
	else if (!mPages.empty())
		mPages.pop_back();
	else
		return false;
	reconcile();
	return true;
}

bool ExternalPanelNavigation::page(int delta)
{
	if (!mContent || !mTabFocus.empty() || mContent->paging.empty())
		return switchTab(static_cast<int>(mTabs.size()) - 1, delta);
	if (mCursor < 0 || (delta != 1 && delta != -1))
		return false;

	int target = mCursor;
	int steps = 0;
	for (int pos = mCursor + delta; pos >= 0 && pos < static_cast<int>(mRows.size()); pos += delta)
	{
		const auto& entry = mRows[pos];
		if (!entry.selectable())
			continue;
		if (mContent->paging == "rows")
		{
			target = pos;
			if (++steps == 5)
				break;
		}
		else if (entry.group && entry.group != mRows[mCursor].group)
		{
			target = pos;
			// Going backwards first finds the last row of the previous group.
			while (pos > 0 && mRows[pos - 1].group == entry.group)
			{
				--pos;
				if (mRows[pos].selectable())
					target = pos;
			}
			break;
		}
	}
	if (target == mCursor)
		return false;
	select(*mContent, *mRows[target].node);
	return true;
}

bool ExternalPanelNavigation::activate(std::string& action)
{
	action.clear();
	if (!mTabFocus.empty())
		return move(0, 1);
	if (mCursor < 0)
		return false;
	const auto& node = *mRows[mCursor].node;
	if (!node.children.empty())
	{
		mPages.push_back(node.id);
		reconcile();
		return true;
	}
	if (node.type != "row" && node.type != "card")
		return false;
	action = node.id;
	return true;
}

// Return a half-open range of whole, adjacent tabs. Keep the closest neighbors
// of the selection visible on both sides when they fit.
std::pair<size_t, size_t> ExternalPanelNavigation::visibleTabs(const std::vector<float>& widths, size_t selected, float available)
{
	if (selected >= widths.size() || available <= 0)
		return {0, 0};
	size_t first = selected, end = selected + 1;
	float room = available - widths[selected];
	for (;;)
	{
		const bool left = first > 0 && widths[first - 1] <= room;
		const bool right = end < widths.size() && widths[end] <= room;
		if (!left && !right)
			return {first, end};
		const size_t before = selected - first, after = end - selected - 1;
		if (left && (!right || before < after || (before == after && widths[first - 1] <= widths[end])))
			room -= widths[--first];
		else
			room -= widths[end++];
	}
}

std::vector<int> ExternalPanelNavigation::visibleRows(int capacity) const
{
	std::vector<int> result;
	if (capacity <= 0 || mRows.empty())
		return result;
	const int size = static_cast<int>(mRows.size());
	int start = std::max(0, mCursor - capacity + 1);
	int end = std::min(size, start + capacity);
	int pinned = -1;
	for (int i = 0; i < size; ++i)
		if (mRows[i].node->pinned)
		{
			pinned = i;
			break;
		}

	// Keep the record in its natural position when visible. Reserve a footer only outside the viewport.
	const bool footer = capacity > 1 && pinned >= 0 && (pinned < start || pinned >= end);
	if (footer)
	{
		start = std::max(0, mCursor - (capacity - 1) + 1);
		end = std::min(size, start + capacity - 1);
	}
	for (int i = start; i < end; ++i)
		result.push_back(i);
	if (footer)
		result.push_back(pinned);
	return result;
}
