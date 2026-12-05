#include "Scripting.h"
#include "Log.h"
#include "utils/Platform.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"
#include "utils/VectorEx.h"
#include "Paths.h"
#include <thread>
#include <set>
#include <map>
#include <mutex>
#include <deque>
#include <chrono>
#include <condition_variable>
#include <atomic>

using namespace Utils::Platform;

namespace Scripting
{
    namespace
    {
        std::atomic<bool> externalEnabled{ false };

        struct EventQueue
        {
            std::mutex lock;
            std::deque<Event> events;
            uint64_t latest = 0;
            Event selection;
            Event lifecycle;
            Event availability;
            const std::string epoch = std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        };

        EventQueue& eventQueue()
        {
            static EventQueue queue;
            return queue;
        }
    }

    void setExternalApiEnabled(bool enabled)
    {
        externalEnabled.store(enabled);
    }

    bool externalApiEnabled()
    {
        return externalEnabled.load();
    }

    uint64_t publishEvent(const std::string& name, const std::vector<std::string>& arguments) noexcept
    {
        if (!externalApiEnabled())
            return 0;

        try
        {
            auto& queue = eventQueue();
            std::lock_guard<std::mutex> lock(queue.lock);
            uint64_t sequence = queue.latest + 1;
            Event event{ sequence, name, arguments };

            if (name == "frontend-selection")
                queue.selection = event;
            if (name == "game-launching" || name == "game-process-starting" ||
                name == "game-process-exited" || name == "frontend-restored")
                queue.lifecycle = event;
            if (name == "frontend-ready" || name == "frontend-unavailable" ||
                name == "game-launching" || name == "game-launch-requested" ||
                name == "sleep" || name == "screensaver-start" || name == "panel-opened")
                queue.availability = event;

            queue.events.push_back(std::move(event));
            queue.latest = sequence;
            if (queue.events.size() > 512)
                queue.events.pop_front();
            return sequence;
        }
        catch (...)
        {
            return 0;
        }
    }

    EventSnapshot getEvents(uint64_t after, const std::string& epoch)
    {
        if (!externalApiEnabled())
            return {};

        auto& queue = eventQueue();
        std::lock_guard<std::mutex> lock(queue.lock);
        bool reset = epoch != queue.epoch || after > queue.latest ||
            (!queue.events.empty() && after < queue.events.front().sequence - 1);
        EventSnapshot result{ queue.epoch, queue.latest, reset, {}, queue.selection, queue.lifecycle, queue.availability };
        if (!reset)
            for (const auto& event : queue.events)
                if (event.sequence > after)
                    result.events.push_back(event);
        return result;
    }


#if WIN32
    static std::thread*                 mScriptQueueThread = nullptr;
    static std::list<std::string>       mScriptQueue;
    static std::mutex			        mScriptQueueLock;
    static std::condition_variable		mScriptQueueEvent;
    static bool                         mExitScriptQueue = false;

    static void executeCommandsThread()
    {
        while (true)
        {
            // Wait for an event to say there is something in the queue
            std::unique_lock<std::mutex> lock(mScriptQueueLock);
            mScriptQueueEvent.wait(lock, []() { return mExitScriptQueue || !mScriptQueue.empty(); });

            if (mExitScriptQueue)
                break;

            if (!mScriptQueue.empty())
            {
                auto command = mScriptQueue.front();
                mScriptQueue.pop_front();

                lock.unlock();
                std::this_thread::yield();

                ProcessStartInfo psi;
                psi.command = command;
                psi.waitForExit = false;
                psi.showWindow = false;
                psi.run();

                LOG(LogDebug) << "  executing: " << command;

                std::this_thread::yield();
            }
        }
    }

    static std::string _lastCommand;

    static void pushCommand(const std::string& command)
    {
        std::unique_lock<std::mutex> lock(mScriptQueueLock);

        if (command == _lastCommand && _lastCommand.find("-selected") != std::string::npos)
            return;

        _lastCommand = command;

        if (mScriptQueueThread == nullptr)
            mScriptQueueThread = new std::thread(&executeCommandsThread);

        mScriptQueue.push_back(command);
        mScriptQueueEvent.notify_one();
    }
#endif

    void exitScriptingEngine()
    {
#if WIN32
        std::unique_lock<std::mutex> lock(mScriptQueueLock);
        mExitScriptQueue = true;
        mScriptQueueEvent.notify_one();
#endif
    }

    static std::set<std::string> _asyncEvents = { "game-start", "game-end", "game-selected", "system-selected", "screensaver-start", "screensaver-stop", "sleep", "wake" };

    static inline bool isAsyncEvent(const std::string& eventName) { return _asyncEvents.find(eventName) != _asyncEvents.cend(); }

    static void executeScript(const std::string& script, const std::string& eventName, const std::string& arg1, const std::string& arg2, const std::string& arg3, bool allowAsync = true)
    {
        std::string command = script;

        if (script.find(" ") != std::string::npos)
            command = "\"" + script + "\"";

        if (!eventName.empty())
            command += " " + eventName;

        for (auto arg : { arg1, arg2, arg3 })
        {
            if (arg.empty())
                break;

            std::string data = arg;
            if (Utils::String::startsWith(data, "\"") && Utils::String::startsWith(data, "\""))
                data = Utils::String::replace(data.substr(1, data.size() - 2), "\"", "");

            data = Utils::String::replace(data, "\"", "");

            if (data.find(" ") != std::string::npos)
                command += " \"" + data + "\"";
            else
                command += " " + data;
        }

#if WIN32
        if (Utils::FileSystem::getExtension(script) == ".ps1")
            command = "powershell " + command;

        std::string stem = Utils::FileSystem::getStem(script);       
        if ((allowAsync && !Utils::String::endsWith(stem, "-wait")) || (eventName != "quit" && Utils::String::endsWith(stem, "-nowait")))
        {            
            LOG(LogDebug) << "  queuing: " << command;

            // Start using a thread to avoid lags
            pushCommand(command);
        }
        else
        {
            LOG(LogDebug) << "  executing: " << command;

            ProcessStartInfo psi;
            psi.command = command;
            psi.waitForExit = true;
            psi.showWindow = false;
            psi.run();
        }       
#else            
        LOG(LogDebug) << "  executing: " << script;

        ProcessStartInfo psi;
        psi.command = command;
        psi.waitForExit = (eventName == "quit");
        psi.showWindow = false;
        // Don't clobber game logs when running scripts
        psi.stderrFilename = "es_script_stderr.log";
        psi.stdoutFilename = "es_script_stdout.log";
        psi.run();
#endif
    }

    static std::set<std::string> _supportedExtensions = { ".exe", ".cmd", ".bat", ".ps1", ".sh", ".py" };

    void fireEvent(const std::string& eventName, const std::string& arg1, const std::string& arg2, const std::string& arg3)
    {
        if (externalApiEnabled())
        {
            try { publishEvent(eventName, { arg1, arg2, arg3 }); }
            catch (...) {}
        }
        LOG(LogDebug) << "fireEvent: " << eventName << " " << arg1 << " " << arg2 << " " << arg3;

        // Process splitted paths scripts
        std::vector<std::string> scriptDirList =
        {
            Paths::getUserEmulationStationPath() + "/scripts/" + eventName,
            Paths::getEmulationStationPath() + "/scripts/" + eventName,
#ifndef WIN32
            "/var/run/emulationstation/scripts/" + eventName
#endif
        };

        for (auto dir : VectorHelper::distinct(scriptDirList, [](auto x) { return x; }))
        {
            auto scripts = Utils::FileSystem::getDirContent(dir);
            for (auto script : scripts)
            {
#if WIN32
                auto ext = Utils::String::toLower(Utils::FileSystem::getExtension(script));
                if (_supportedExtensions.find(ext) == _supportedExtensions.cend())
                    continue;
#endif
                executeScript(script, "", arg1, arg2, arg3, isAsyncEvent(eventName));
            }
        }

        // Process single scripts. This type of scripts are called with the event name as 1st arg
        std::vector<std::string> paths =
        {
            Paths::getUserEmulationStationPath() + "/scripts",
            Paths::getEmulationStationPath() + "/scripts",
#ifndef WIN32
            "/var/run/emulationstation/scripts"
#endif
        };

        for (auto dir : VectorHelper::distinct(paths, [](auto x) { return x; }))
        {
            if (!Utils::FileSystem::exists(dir))
                continue;

            for (auto script : Utils::FileSystem::getDirectoryFiles(dir))
            {
                if (script.directory)
                    continue;

                auto ext = Utils::String::toLower(Utils::FileSystem::getExtension(script.path));
                if (_supportedExtensions.find(ext) == _supportedExtensions.cend())
                    continue;

                executeScript(script.path, eventName, arg1, arg2, arg3, isAsyncEvent(eventName));
            }
        }
    }
} // Scripting::
