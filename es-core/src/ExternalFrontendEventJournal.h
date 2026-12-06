#pragma once

#include "Scripting.h"
#include <deque>
#include <mutex>
#include <utility>

namespace Scripting
{
	class ExternalFrontendEventJournal
	{
	public:
		explicit ExternalFrontendEventJournal(std::string epoch) : mEpoch(std::move(epoch)) {}

		uint64_t publish(const std::string& name, const std::vector<std::string>& arguments)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			Event event{ mLatest + 1, name, arguments };
			Event selection, lifecycle, availability, gameMenu;
			if (name == "game-options-opened")
				gameMenu = event;
			const bool closeMenu = name == "game-options-closed" && !arguments.empty() &&
				arguments[0] == std::to_string(mGameMenu.sequence);
			if (name == "frontend-selection")
				selection = event;
			if (name == "game-launching" || name == "game-process-starting" ||
				name == "game-process-exited" || name == "frontend-restored")
				lifecycle = event;
			if (name == "frontend-ready" || name == "frontend-unavailable" ||
				name == "game-launching" || name == "game-launch-requested" ||
				name == "sleep" || name == "screensaver-start" || name == "panel-opened")
				availability = event;

			// Complete all allocating copies before advancing the cursor or retained state.
			mEvents.push_back(std::move(event));
			if (selection.sequence != 0) mSelection = std::move(selection);
			if (lifecycle.sequence != 0) mLifecycle = std::move(lifecycle);
			if (availability.sequence != 0) mAvailability = std::move(availability);
			if (gameMenu.sequence != 0 || closeMenu) mGameMenu = std::move(gameMenu);
			++mLatest;
			if (mEvents.size() > 512) mEvents.pop_front();
			return mLatest;
		}

		EventSnapshot read(uint64_t after, const std::string& epoch)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			bool reset = epoch != mEpoch || after > mLatest ||
				(!mEvents.empty() && after < mEvents.front().sequence - 1);
			EventSnapshot result{ mEpoch, mLatest, reset, {}, mSelection, mLifecycle, mAvailability, mGameMenu };
			if (!reset)
				for (const auto& event : mEvents)
					if (event.sequence > after) result.events.push_back(event);
			return result;
		}

	private:
		std::mutex mMutex;
		std::deque<Event> mEvents;
		const std::string mEpoch;
		uint64_t mLatest = 0;
		Event mSelection, mLifecycle, mAvailability, mGameMenu;
	};
}
