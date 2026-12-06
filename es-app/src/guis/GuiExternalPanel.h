#pragma once

#include "components/MenuComponent.h"
#include "guis/ExternalPanelView.h"
#include <map>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct ExternalPanelItem
{
	std::string id;
	std::string type;
	std::string label;
	std::string value;
	bool enabled = true;
	std::vector<std::pair<std::string, std::string>> options;
};

class ExternalPanelBrowser;
class GuiGameOptions;

struct ExternalPanelSnapshot
{
	ExternalPanelNode view;
	std::vector<ExternalPanelBinding> actions;
	std::string focusId;
};

struct ExternalPanelDefinition
{
	std::string id;
	std::string title;
	bool fullscreen = false;
	std::string dock;
	int widthPercent = 42;
	std::shared_ptr<const ExternalPanelSnapshot> snapshot;
	int leaseSeconds = 120;
	uint64_t selectionSequence = 0;
	uint64_t gameMenuInstance = 0;
	std::vector<ExternalPanelItem> items;
};

struct ExternalPanelPatch
{
	std::shared_ptr<const ExternalPanelSnapshot> snapshot;
	std::string component;
	std::string label;
	std::string value;
	bool hasLabel = false;
	bool hasValue = false;
	bool hasEnabled = false;
	bool keepalive = false;
	bool enabled = true;
};

class GuiExternalPanel : public GuiComponent
{
public:
	~GuiExternalPanel() override;
	bool input(InputConfig* config, Input input) override;
	void update(int deltaTime) override;
	void topWindow(bool isTop) override;
	std::vector<HelpPrompt> getHelpPrompts() override;

	static bool validId(const std::string& id);
	static bool parseDefinition(const std::string& body, ExternalPanelDefinition& definition);
	static bool readDefinition(const rapidjson::Value& object, ExternalPanelDefinition& definition);
	static bool parsePatch(const std::string& body, ExternalPanelPatch& patch);

	static std::string checkNavigationSource(Window* window, const std::string& id, uint64_t instance, GuiGameOptions*& host);
	static std::string checkDefinition(Window* window, const ExternalPanelDefinition& definition, GuiComponent* replacing = nullptr);
	static std::string open(Window* window, const ExternalPanelDefinition& definition);
	static std::string patch(Window* window, const std::string& id, uint64_t instance, const ExternalPanelPatch& patch);
	static std::string close(Window* window, const std::string& id, uint64_t instance);

private:
	struct Row
	{
		ExternalPanelItem spec;
		std::shared_ptr<TextComponent> label;
		std::shared_ptr<GuiComponent> value;
	};

	GuiExternalPanel(Window* window, const ExternalPanelDefinition& definition);
	static GuiExternalPanel* find(Window* window, const std::string& id);
	void addItem(const ExternalPanelItem& item, bool setCursor);
	void layout();
	void updateRow(Row& row);
	bool applyPatch(const ExternalPanelPatch& patch);
	void snapshot(const ExternalPanelSnapshot& data);
	void publishInput(const ExternalPanelBinding& binding, const std::string& focusId);
	void focusChanged(const std::vector<std::string>& previous);
	bool expired() const;
	void renew();
	std::string instanceString() const;

	MenuComponent mMenu;
	std::string mId;
	bool mFullscreen;
	std::string mDock;
	int mWidthPercent;
	std::unique_ptr<ExternalPanelBrowser> mBrowser;
	std::vector<ExternalPanelBinding> mActions;
	ExternalPanelInputMap mInputMap;
	bool mUpdating = false;
	bool mCloseRequested = false;
	std::string mCloseReason = "removed";
	uint64_t mInstance = 0;
	int mLeaseSeconds;
	std::chrono::steady_clock::time_point mDeadline;
	std::chrono::steady_clock::time_point mInputAfter;
	std::map<std::string, Row> mRows;
	static std::vector<GuiExternalPanel*> sPanels;
};
