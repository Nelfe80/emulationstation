#pragma once

#include "ExternalPanelView.h"

class ExternalPanelNavigation
{
  public:
	ExternalPanelNavigation() = default;
	void replace(const ExternalPanelNode& view, const std::string& focusId);
	const std::vector<std::string>& focusPath() const
	{
		return mFocusPath;
	}
	bool nested() const
	{
		return !mPages.empty() || !mTabFocus.empty();
	}
	bool canYieldToMenu() const
	{
		return mPages.empty();
	}
	bool move(int dx, int dy);
	bool page(int delta);
	bool activate(std::string& action);
	bool back();

  protected:
	struct Entry
	{
		const ExternalPanelNode* node;
		const ExternalPanelNode* group;
		bool selectable() const
		{
			return node->type != "group" && node->enabled && (!group || group->enabled);
		}
	};

	std::vector<int> visibleRows(int capacity) const;
	static std::pair<size_t, size_t> visibleTabs(const std::vector<float>& widths, size_t selected, float available);
	ExternalPanelNode mRoot;
	std::map<std::string, std::string> mSelections;
	std::string mTabFocus;
	std::vector<const ExternalPanelNode*> mTabs;
	const ExternalPanelNode* mContent = nullptr;
	std::vector<Entry> mRows;
	int mCursor = -1;

  private:
	ExternalPanelNavigation(const ExternalPanelNavigation&) = delete;
	ExternalPanelNavigation& operator=(const ExternalPanelNavigation&) = delete;

	void reconcile();
	void select(const ExternalPanelNode& container, const ExternalPanelNode& child);
	bool switchTab(int index, int delta);
	bool focus(const ExternalPanelNode& node, const std::string& id);
	std::vector<std::string> mPages;
	std::vector<std::string> mFocusPath;
};
