#pragma once

#include "GuiComponent.h"
#include "guis/ExternalPresentation.h"
#include <chrono>
#include <cstdint>

class ButtonComponent;
class FileData;

struct ExternalSceneAction
{
	std::string id, label;
};

struct ExternalSceneDefinition
{
	std::string id, phase;
	uint64_t selectionSequence = 0;
	uint64_t session = 0;
	int leaseSeconds = 120;
	ExternalPresentationLayout layout;
	std::vector<ExternalSceneAction> actions;
};

struct ExternalScenePatch
{
	std::shared_ptr<ExternalPresentationLayout> layout;
	std::vector<ExternalSceneAction> actions;
	bool replaceActions = false;
};

class GuiExternalScene : public GuiComponent
{
public:
	static void afterFrame(Window* window);
	static bool parseDefinition(const std::string& body, ExternalSceneDefinition& definition);
	static bool parsePatch(const std::string& body, ExternalScenePatch& patch);
	static std::string open(Window* window, const ExternalSceneDefinition& definition);
	static std::string patch(Window* window, const std::string& id, uint64_t instance, const ExternalScenePatch& patch);
	static std::string close(Window* window, const std::string& id, uint64_t instance);
	static std::string launch(Window* window, const std::string& id, uint64_t instance);

	~GuiExternalScene() override;
	bool input(InputConfig* config, Input input) override;
	void render(const Transform4x4f& parent) override;
	void update(int deltaTime) override;
	void topWindow(bool isTop) override;
	std::vector<HelpPrompt> getHelpPrompts() override;

private:
	GuiExternalScene(Window* window, const ExternalSceneDefinition& definition);
	static GuiExternalScene* find(Window* window, const std::string& id, uint64_t instance);
	void setActions(const std::vector<ExternalSceneAction>& actions);
	void selectAction(size_t index);
	void activateAction(size_t index);
	void renew();

	std::string mId, mCloseReason;
	uint64_t mInstance = 0, mSelectionSequence, mSession;
	int mLeaseSeconds;
	std::chrono::steady_clock::time_point mDeadline;
	ExternalPresentation mPresentation;
	std::vector<std::string> mActionIds;
	std::vector<std::unique_ptr<ButtonComponent>> mButtons;
	size_t mSelected = 0;
	bool mDrewSettledFrame = false;
	bool mPresented = false;
	bool mConfirmHeld = false;
};
