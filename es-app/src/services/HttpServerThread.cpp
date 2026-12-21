#include "HttpServerThread.h"
#include "romm/RommConfig.h"
#include "romm/RommSync.h"
#include "httplib.h"
#include "Log.h"

#ifdef WIN32
#include <Windows.h>
#endif

#include "utils/Platform.h"
#include "Gamelist.h"
#include "SystemData.h"
#include "FileData.h"
#include "views/ViewController.h"
#include <rapidjson/document.h>
#include "Scripting.h"
#include "guis/GuiExternalPanel.h"
#include "services/ExternalNavigation.h"
#include "services/ExternalLaunchSession.h"
#include "services/SessionLauncherWin32.h"
#include "Paths.h"
#include "services/ExternalOverlay.h"
#include "services/ExternalThemeDataRequest.h"
#include "guis/GuiExternalScene.h"
#include <atomic>
#include <chrono>
#include <unordered_map>
#include "CollectionSystemManager.h"
#include "guis/GuiMenu.h"
#include "guis/GuiMsgBox.h"
#include "utils/FileSystemUtil.h"
#include "HttpApi.h"
#include "Settings.h"
#include "ApiSystem.h"

#include "ThreadedHasher.h"
#include "scrapers/ThreadedScraper.h"
#include "guis/GuiUpdate.h"
#ifdef BATOCERA
#include "controlcenter/ControlCenterApp.h"
#endif
#include "ContentInstaller.h"
#include "InputManager.h"
#include "AudioManager.h"
#include "streaming/MusicService.h"
#include <fstream>

/* 

Misc APIS
-----------------
GET  /caps                                                      -> capability info
GET  /restart
GET  /quit
GET  /emukill
GET  /reloadgames
GET  /romm_sync                                                 -> RomM "SYNCHRONIZE NOW" (?full=1 : FULL RESYNC). 200 started, 409 already running, 503 RomM not enabled or not paired
POST /messagebox												-> body must contain the message text as text/plain
POST /notify													-> body must contain the message text as text/plain
POST /launch													-> body must contain the exact file path as text/plain
POST /input														-> body must contain an input name (left, right, up, down, a, b...) as text/plain
GET  /runningGame
GET  /isIdle

Music APIs (batocera)
-----------------
GET  /music														-> what plays, the source, the volumes
GET  /music/cover												-> the cover of a local file
POST /music/toggle|next|previous
GET  /music/sources
POST /music/source												-> body : a source id
GET  /music/playlists
POST /music/playlist											-> body : a playlist id
POST /music/volume												-> body : 0 to 100, +5 or -5
POST /music/ingamevolume										-> body : the same, for the streams that keep playing in games
POST /music/ingames												-> body : 1 or 0, keep the streams playing in games
GET  /music/queue												-> the tracks that follow, as a control center gallery
POST /music/skipto												-> body : an index of /music/queue

System/Games APIS
-----------------
GET  /systems
GET  /systems/{systemName}
GET  /systems/{systemName}/logo
GET  /systems/{systemName}/games/{gameId}		
POST /systems/{systemName}/games/{gameId}						-> body must contain the game metadata to save as application/json
GET  /systems/{systemName}/games/{gameId}/media/{mediaType}
POST /systems/{systemName}/games/{gameId}/media/{mediaType}		-> body must contain the file bytes to save. Content-type must be valid.

Store APIs
----------
POST /addgames/{systemName}										-> body must contain partial gamelist.xml file as application/xml
POST /removegames/{systemName}									-> body must contains partial gamelist.xml file as application/xml

File APIs
---------
GET /resources/{path relative to resources}"					-> any file in resources
GET /{path relative to resources/services}"						-> any other file in resources/services

*/
HttpServerThread::HttpServerThread(Window* window) : mWindow(window)
{
	LOG(LogDebug) << "HttpServerThread : Starting";

	mHttpServer = nullptr;

	// creer le thread
	mFirstRun = true;
	mRunning = true;
	mThread = new std::thread(&HttpServerThread::run, this);
}

HttpServerThread::~HttpServerThread()
{
	LOG(LogDebug) << "HttpServerThread : Exit";

	if (mHttpServer != nullptr)
	{
		mHttpServer->stop();
		delete mHttpServer;
		mHttpServer = nullptr;
	}

	mRunning = false;
	mThread->join();
	delete mThread;
}

static std::map<std::string, std::string> mimeTypes = 
{
	{ "txt", "text/plain" },
	{ "html", "text/html" },
	{ "htm", "text/html" },
	{ "css", "text/css" },
	{ "jpeg", "image/jpg" },
	{ "jpg", "image/jpg" },
	{ "png", "image/png" },
	{ "gif", "image/gif" },
	{ "webp", "image/webp" },
	{ "svg", "image/svg+xml" },
	{ "ico", "image/x-icon" },
	{ "json", "application/json" },
	{ "pdf", "application/pdf" },
	{ "js", "application/javascript" },
	{ "wasm", "application/wasm" },
	{ "xml", "application/xml" },
	{ "xhtml", "application/xhtml+xml" }
};

std::string HttpServerThread::getMimeType(const std::string &path)
{
	auto ext = Utils::String::toLower(Utils::FileSystem::getExtension(path));
	if (ext[0] == '.')
		ext = ext.substr(1);

	auto it = mimeTypes.find(ext);
	if (it != mimeTypes.cend())
		return it->second;
	
	return "text/plain";
}

static bool isAllowed(const httplib::Request& req, httplib::Response& res)
{
	if (req.remote_addr != "127.0.0.1" && !Settings::getInstance()->getBool("PublicWebAccess"))
	{
		LOG(LogWarning) << "HttpServerThread : Access disabled for " + req.remote_addr;

		res.set_content("403 - Forbidden", "text/html");
		res.status = 403;
		return false;
	}

	return true;
}

static bool isExternalApiAllowed(const httplib::Request& req, httplib::Response& res)
{
	if (!Scripting::externalApiEnabled())
	{
		res.status = 404;
		return false;
	}

	auto host = Utils::String::toLower(req.get_header_value("Host"));
	if (req.remote_addr != "127.0.0.1" || (host != "127.0.0.1:1234" && host != "localhost:1234") ||
		req.has_header("Origin") || req.has_header("Sec-Fetch-Site"))
	{
		res.status = 403;
		return false;
	}
	return true;
}

static std::atomic<int> pendingExternalCommands{ 0 };
static std::atomic<uint64_t> externalRequestCounter{ 0 };

static bool readExternalInstance(const httplib::Request& req, uint64_t& instance)
{
	auto value = req.get_param_value("instance");
	if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
		return false;
	try { instance = std::stoull(value); }
	catch (...) { return false; }
	return instance != 0;
}

static void queueExternalCommand(Window* window, const std::string& operation, const std::string& id,
	const std::function<void(const std::string&)>& dispatch, httplib::Response& res)
{
	if (pendingExternalCommands.fetch_add(1) >= 32)
	{
		--pendingExternalCommands;
		res.status = 429;
		return;
	}

	auto requestId = std::to_string(++externalRequestCounter);
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	try
	{
		window->postToUiThread([requestId, operation, id, dispatch, deadline]()
		{
			--pendingExternalCommands;
			if (std::chrono::steady_clock::now() > deadline)
			{
				Scripting::publishEvent("command-result", { requestId, operation, id, "expired" });
				return;
			}
			try { dispatch(requestId); }
			catch (...) { Scripting::publishEvent("command-result", { requestId, operation, id, "internal-error" }); }
		}, nullptr, false);
	}
	catch (...)
	{
		--pendingExternalCommands;
		res.status = 503;
		return;
	}
	res.set_content("{\"requestId\":\"" + requestId + "\"}", "application/json");
	res.status = 202;
}

static void postExternalCommand(Window* window, const std::string& operation, const std::string& id,
	const std::function<std::string()>& command, httplib::Response& res)
{
	queueExternalCommand(window, operation, id, [operation, id, command](const std::string& requestId) {
		auto error = command();
		Scripting::publishEvent("command-result", { requestId, operation, id, error });
	}, res);
}

// Panels, passive overlays and interactive scenes share the same HTTP lifetime.
// Each object validates its own payload and handles all GUI work on the UI thread.
template<typename Definition, typename Patch>
static void registerExternalSurface(httplib::Server& server, Window* window, const std::string& name,
	bool (*parseDefinition)(const std::string&, Definition&), bool (*parsePatch)(const std::string&, Patch&),
	std::string (*open)(Window*, const Definition&),
	std::string (*update)(Window*, const std::string&, uint64_t, const Patch&),
	std::string (*close)(Window*, const std::string&, uint64_t))
{
	const auto path = "/" + name;
	const auto instancePath = path + "/([A-Za-z0-9._-]+)";
	server.Post(path.c_str(), [=](const httplib::Request& req, httplib::Response& res) {
		if (!isExternalApiAllowed(req, res))
			return;
		Definition definition;
		if (!parseDefinition(req.body, definition))
		{
			res.status = 400;
			return;
		}
		postExternalCommand(window, name + ".open", definition.id, [=]() { return open(window, definition); }, res);
	});
	server.Patch(instancePath.c_str(), [=](const httplib::Request& req, httplib::Response& res) {
		if (!isExternalApiAllowed(req, res))
			return;
		const std::string id = req.matches[1];
		uint64_t instance = 0;
		Patch patch;
		if (!GuiExternalPanel::validId(id) || !readExternalInstance(req, instance) || !parsePatch(req.body, patch))
		{
			res.status = 400;
			return;
		}
		postExternalCommand(window, name + ".patch", id, [=]() { return update(window, id, instance, patch); }, res);
	});
	server.Delete(instancePath.c_str(), [=](const httplib::Request& req, httplib::Response& res) {
		if (!isExternalApiAllowed(req, res))
			return;
		const std::string id = req.matches[1];
		uint64_t instance = 0;
		if (!GuiExternalPanel::validId(id) || !readExternalInstance(req, instance))
		{
			res.status = 400;
			return;
		}
		postExternalCommand(window, name + ".close", id, [=]() { return close(window, id, instance); }, res);
	});
}

static bool readNavigationRequest(const std::string& body, ExternalNavigationRequest& target)
{
	using ExternalPanelSchema::fields;
	using ExternalPanelSchema::stringField;

	rapidjson::Document doc;
	if (body.size() > 65536 || body.find('\0') != std::string::npos ||
		doc.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body.c_str()).HasParseError() ||
		!fields(doc, { "view", "system", "collection", "path", "fromPanel", "panel", "openGameMenu" }) ||
		!stringField(doc, "system", target.system, 160, true) ||
		!stringField(doc, "collection", target.collection, 160) || !stringField(doc, "path", target.path, 8192))
		return false;

	target.view = target.path.empty() ? "system" : "gamelist";
	if (!stringField(doc, "view", target.view, 16) || (target.view != "system" && target.view != "gamelist") ||
		(target.view == "system" && !target.path.empty()) || (!target.collection.empty() && target.path.empty()) ||
		(doc.HasMember("path") && target.path.empty()) || (doc.HasMember("collection") && target.collection.empty()))
		return false;

	if (doc.HasMember("fromPanel"))
	{
		const auto& source = doc["fromPanel"];
		if (!fields(source, { "id", "instance" }) || !stringField(source, "id", target.sourcePanel, 80, true) ||
			!GuiExternalPanel::validId(target.sourcePanel) || !source.HasMember("instance") ||
			!source["instance"].IsUint64() || source["instance"].GetUint64() == 0)
			return false;
		target.sourceInstance = source["instance"].GetUint64();
	}
	if (doc.HasMember("panel"))
	{
		auto panel = std::make_shared<ExternalPanelDefinition>();
		if (!GuiExternalPanel::readDefinition(doc["panel"], *panel) ||
			panel->selectionSequence != 0 || panel->gameMenuInstance != 0)
			return false;
		target.panel = panel;
	}
	if (doc.HasMember("openGameMenu"))
	{
		if (!doc["openGameMenu"].IsBool())
			return false;
		target.openGameMenu = doc["openGameMenu"].GetBool();
		if (target.openGameMenu && (target.path.empty() || !target.panel || target.panel->dock.empty()))
			return false;
	}
	return true;
}

void HttpServerThread::run()
{
	mHttpServer = new httplib::Server();
	
	mHttpServer->new_task_queue = [] {
		return new httplib::ThreadPool(2, CPPHTTPLIB_THREAD_POOL_COUNT);
	};
	
	mHttpServer->Get("/", [=](const httplib::Request & req, httplib::Response &res) 
	{
		if (!isAllowed(req, res))
			return;

		res.set_redirect("/index.html");
	});

	mHttpServer->Get("/favicon.png", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		auto data = ResourceManager::getInstance()->getFileData(":/window_icon_256.png");
		if (data.ptr)
			res.set_content((char*)data.ptr.get(), data.length, "image/png");
	});

	mHttpServer->Get("/index.html", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		auto data = ResourceManager::getInstance()->getFileData(":/services/index.html");
		if (data.ptr)
		{
			res.set_content((char*)data.ptr.get(), data.length, "text/html");
			return;
		}

		res.set_content(
			"<!DOCTYPE html>\r\n"
		    "<html lang='fr'>\r\n"
			"<head>\r\n"			
			"<title>EmulationStation services</title>\r\n"
			"<link rel=\"shortcut icon\" href=\"favicon.png\">\r\n"
			"</head>\r\n"
			"<body style='font-family: Open Sans, sans-serif;'>\r\n"
			"<p>EmulationStation services</p>\r\n"

			"<script type='text/javascript'>\r\n"

			"function quitES() {\r\n"
			"var xhr = new XMLHttpRequest();\r\n"			
			"xhr.open('GET', '/quit');\r\n"
			"xhr.send(); }\r\n"

			"function reloadGamelists() {\r\n"
			"var xhr = new XMLHttpRequest();\r\n"
			"xhr.open('GET', '/reloadgames');\r\n"
			"xhr.send(); }\r\n"

			"function emuKill() {\r\n"
			"var xhr = new XMLHttpRequest();\r\n"
			"xhr.open('GET', '/emukill');\r\n"
			"xhr.send(); }\r\n"

			"</script>\r\n"

			"<img src='vid.jpg'/>\r\n"

			"<input type='button' value='Reload games' onClick='reloadGamelists()'/>\r\n"
			"<br/>"
			"<input type='button' value='Quit' onClick='quitES()'/>\r\n"
			"<br/>"
			"<input type='button' value='Kill emulator' onClick='emuKill()'/>\r\n"

			"</body>\r\n</html>", "text/html");
	});

	mHttpServer->Get("/quit", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

#if BATOCERA
		// http://127.0.0.1/quit?confirm=switchscreen
		if (req.has_param("confirm") && req.get_param_value("confirm") == "switchscreen") 
		{
			Window* win = mWindow;
			mWindow->postToUiThread([win]() { win->pushGui(new GuiMsgBox(win, _("DO YOU WANT TO SWITCH THE SCREEN ?"), _("YES"), [] { Utils::Platform::quitES(); }, _("NO"), nullptr)); });
			return;
		}
#endif

		// http://127.0.0.1/quit?confirm=menu
		if (req.has_param("confirm") && req.get_param_value("confirm") == "menu")
		{
			Window* win = mWindow;
			mWindow->postToUiThread([win]() { GuiMenu::openQuitMenu_static(win); });
			return;
		}

		Utils::Platform::quitES();
	});

	mHttpServer->Get("/restart", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		Utils::Platform::quitES(Utils::Platform::QuitMode::REBOOT);
	});

	mHttpServer->Get("/emukill", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		ApiSystem::getInstance()->emuKill();
	});

	mHttpServer->Get("/caps", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getCaps(), "application/json");
	});

	mHttpServer->Get("/events", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isExternalApiAllowed(req, res))
			return;

		uint64_t after = 0;
		if (req.has_param("after"))
		{
			auto value = req.get_param_value("after");
			if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
			{
				res.status = 400;
				return;
			}
			try { after = std::stoull(value); }
			catch (...) { res.status = 400; return; }
		}

		auto snapshot = Scripting::getEvents(after, req.get_param_value("epoch"));
		rapidjson::StringBuffer buffer;
		rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
		writer.StartObject();
		writer.Key("epoch"); writer.String(snapshot.epoch.c_str());
		writer.Key("latest"); writer.Uint64(snapshot.latest);
		writer.Key("reset"); writer.Bool(snapshot.reset);
		auto writeEvent = [&](const Scripting::Event& event)
		{
			if (event.sequence == 0)
			{
				writer.Null();
				return;
			}
			writer.StartObject();
			writer.Key("sequence"); writer.Uint64(event.sequence);
			writer.Key("event"); writer.String(event.name.c_str());
			writer.Key("args"); writer.StartArray();
			for (const auto& argument : event.arguments)
				writer.String(argument.data(), static_cast<rapidjson::SizeType>(argument.size()));
			writer.EndArray();
			writer.EndObject();
		};
		writer.Key("state"); writer.StartObject();
		writer.Key("selection"); writeEvent(snapshot.selection);
		writer.Key("lifecycle"); writeEvent(snapshot.lifecycle);
		writer.Key("availability"); writeEvent(snapshot.availability);
		writer.Key("gameMenu"); writeEvent(snapshot.gameMenu);
		writer.EndObject();
		writer.Key("events"); writer.StartArray();
		for (const auto& event : snapshot.events)
			writeEvent(event);
		writer.EndArray();
		writer.EndObject();
		res.set_header("Cache-Control", "no-store");
		res.set_content(buffer.GetString(), "application/json");
	});

	mHttpServer->Get("/systems", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getSystemList(), "application/json");
	});

#ifdef BATOCERA
	mHttpServer->Get("/controlcenter", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (FileData::GetRunningGame() != nullptr || !canShowControlCenterInProcess())
		{
			res.set_content("{\"msg\":\"NOT IN FRONT\"}", "application/json");
			res.status = 409;
			return;
		}

		Window* window = mWindow;
		mWindow->postToUiThread([window]() { toggleControlCenterInProcess(window); });
		res.set_content("{\"msg\":\"OK\"}", "application/json");
	});
#endif

	mHttpServer->Get("/runningGame", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string ret = HttpApi::getRunnningGameInfo();
		if (ret.empty())
		{
			res.set_content("{\"msg\":\"NO GAME RUNNING\"}", "application/json");
			res.status = 201;
		}
		else
			res.set_content(ret, "application/json");
	});

#ifdef BATOCERA
	mHttpServer->Get("/runningGame/savestates", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getRunningGameSaveStates(), "application/json");
	});

	mHttpServer->Get("/runningGame/achievements", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getRunningGameAchievements(), "application/json");
	});

	mHttpServer->Get("/runningGame/achievements/summary", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getRunningGameAchievementsSummary(), "text/plain");
	});

	// body: the slot to start again from, as listed above
	mHttpServer->Post("/runningGame/savestates/load", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (!FileData::restartRunningGameAtState(atoi(req.body.c_str())))
		{
			res.set_content("{\"msg\":\"NO SUCH STATE\"}", "application/json");
			res.status = 404;
			return;
		}

		res.set_content("{\"msg\":\"OK\"}", "application/json");
	});

	// The music the control center drives. While a game runs the UI thread waits for it :
	// the streams are driven from here then, the local music has stopped anyway
	auto onAudio = [this](const std::function<void()>& func)
	{
		if (FileData::GetRunningGame() != nullptr)
			func();
		else
			mWindow->postToUiThread([func]() { func(); });
	};

	auto ok = [](httplib::Response& res) { res.set_content("{\"msg\":\"OK\"}", "application/json"); };

	mHttpServer->Get("/music", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getMusicInfo(), "application/json");
	});

	mHttpServer->Get("/music/cover", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string cover = AudioManager::getInstance()->getMusicInfo().cover;
		if (cover.empty() || Utils::String::startsWith(cover, "http") || !Utils::FileSystem::exists(cover))
		{
			res.status = 404;
			return;
		}

		std::ifstream file(cover, std::ios::binary);
		std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		res.set_content(data, Utils::String::toLower(Utils::FileSystem::getExtension(cover)) == ".png" ? "image/png" : "image/jpeg");
	});

	mHttpServer->Post(R"(/music/(toggle|next|previous))", [onAudio, ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string action = req.matches[1];
		onAudio([action]
		{
			auto audio = AudioManager::getInstance();
			if (action == "toggle")
				audio->togglePause();
			else if (action == "next")
				audio->nextSong();
			else
				audio->previousSong();
		});
		ok(res);
	});

	mHttpServer->Post("/music/skipto", [ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		auto service = MusicService::getSelected();
		if (service != nullptr)
			service->skipTo(atoi(req.body.c_str()));
		ok(res);
	});

	mHttpServer->Get("/music/sources", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getMusicSources(), "application/json");
	});

	// body : a source id from /music/sources
	mHttpServer->Post("/music/source", [onAudio, ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string id = Utils::String::trim(req.body);
		onAudio([id]
		{
			Settings::getInstance()->setString("audio.source", id == "local" ? "" : id);
			Settings::getInstance()->saveFile();
			AudioManager::getInstance()->changeSource();
		});
		ok(res);
	});

	mHttpServer->Get("/music/playlists", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getMusicPlaylists(), "application/json");
	});

	// body : a playlist id from /music/playlists
	mHttpServer->Post("/music/playlist", [onAudio, ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string id = Utils::String::trim(req.body);
		onAudio([id]
		{
			auto service = MusicService::getSelected();
			if (service == nullptr)
				return;

			Settings::getInstance()->setString("audio." + service->getId() + ".playlist", id);
			Settings::getInstance()->saveFile();
			service->play(id);
		});
		ok(res);
	});

	// body : 0 to 100, or +5 / -5
	mHttpServer->Post(R"(/music/(volume|ingamevolume))", [onAudio, ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string value = Utils::String::trim(req.body);
		bool ingame = req.matches[1] == "ingamevolume";
		onAudio([value, ingame]
		{
			bool inGame = FileData::GetRunningGame() != nullptr;
			std::string name = ingame ? "audio.ingame_volume" : "MusicVolume";

			int volume = atoi(value.c_str());
			if (!value.empty() && (value[0] == '+' || value[0] == '-'))
				volume += std::min(100, Settings::getInstance()->getInt(name));

			volume = std::max(0, std::min(100, volume));
			Settings::getInstance()->setInt(name, volume);
			Settings::getInstance()->saveFile();

			// ES applies the music volume itself, the game holds it : set the stream's
			auto service = MusicService::getSelected();
			if (ingame && inGame && service != nullptr)
				service->setVolume(volume);
		});
		ok(res);
	});

	// body : 1 or 0
	mHttpServer->Post("/music/ingames", [onAudio, ok](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		bool on = Utils::String::trim(req.body) == "1";
		onAudio([on]
		{
			Settings::getInstance()->setBool("audio.stream_in_games", on);
			Settings::getInstance()->saveFile();
		});
		ok(res);
	});

	mHttpServer->Get("/music/queue", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		res.set_content(HttpApi::getMusicQueue(), "application/json");
	});
#endif

	mHttpServer->Get("/isIdle", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		bool idle = 
			HttpApi::getRunnningGameInfo().empty() && 
			!ThreadedScraper::isRunning() && 
			!ContentInstaller::isRunning() &&
			!ThreadedHasher::isRunning() && 
			GuiUpdate::state != GuiUpdateState::UPDATER_RUNNING;

		if (idle)
		{
			res.set_content("[ true ]", "application/json");
			res.status = 200;
		}
		else
		{
			res.set_content("[ false ]", "application/json");
			res.status = 201;
		}
	});	

	mHttpServer->Get(R"(/systems/(/?.*)/logo)", [](const httplib::Request& req, httplib::Response& res)
	{		
		if (!isAllowed(req, res))
			return;

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			auto theme = system->getTheme();
			if (theme != nullptr)
			{
				const ThemeData::ThemeElement* elem = theme->getElement("system", "logo", "image");
				if (elem && elem->has("path"))
				{
					std::string logo = elem->get<std::string>("path");
					auto data = ResourceManager::getInstance()->getFileData(logo);
					if (data.ptr)
					{
						res.set_content((char*)data.ptr.get(), data.length, getMimeType(logo).c_str());
						return;
					}
				}
			}
		}

		res.set_content("404 not found", "text/html");
		res.status = 404;
	});
	
	mHttpServer->Get(R"(/systems/(/?.*)/games)", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			res.set_content(HttpApi::getSystemGames(system), "application/json");
			return;
		}
		
		res.set_content("404 system not found", "text/html");
		res.status = 404;		
	});

	mHttpServer->Get(R"(/systems/(/?.*)/games/(/?.*)/media/(/?.*))", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			std::string gameId = req.matches[2];
			auto game = HttpApi::findFileData(system, gameId);
			if (game != nullptr)
			{
				std::string metadataName = req.matches[3];

				if (game->getMetadata().getType(metadataName) == MD_PATH)
				{
					std::string path = game->getMetadata().get(metadataName);
					if (!path.empty())
					{
						auto data = ResourceManager::getInstance()->getFileData(path);
						if (data.ptr)
						{
							res.set_content((char*)data.ptr.get(), data.length, getMimeType(path).c_str());
							return;
						}

						return;
					}
				}
			}
		}

		res.set_content("404 media not found", "text/html");
		res.status = 404;
	});

	mHttpServer->Post(R"(/systems/(/?.*)/games/(/?.*)/media/(/?.*))", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		if (!req.has_header("Content-Type"))
		{
			res.set_content("400 missing content-type", "text/html");
			res.status = 400;
			return;
		}

		std::string contentType = req.get_header_value("Content-Type");
		
		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			std::string gameId = req.matches[2];
			auto game = HttpApi::findFileData(system, gameId);
			if (game != nullptr)
			{
				std::string metadataName = req.matches[3];

				if (game->getMetadata().getType(metadataName) == MD_PATH)
				{
					if (HttpApi::ImportMedia(game, metadataName, contentType, req.body))
					{
						if (ViewController::hasInstance())
							mWindow->postToUiThread([game]() { ViewController::get()->onFileChanged(game, FileChangeType::FILE_METADATA_CHANGED); });

						return;
					}
				}
			}
		}

		res.set_content("404 media not found", "text/html");
		res.status = 404;
	});


	mHttpServer->Post(R"(/systems/(/?.*)/games/(/?.*))", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			std::string gameId = req.matches[2];
			auto game = HttpApi::findFileData(system, gameId);
			if (game != nullptr)
			{
				if (HttpApi::ImportFromJson(game, req.body))
				{
					if (ViewController::hasInstance())
						mWindow->postToUiThread([game]() { ViewController::get()->onFileChanged(game, FileChangeType::FILE_METADATA_CHANGED); });					

					return;
				}
			}
		}

		res.set_content("404 game not found", "text/html");
		res.status = 404;
	});


	mHttpServer->Get(R"(/systems/(/?.*)/games/(/?.*))", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			std::string gameId = req.matches[2];
			auto game = HttpApi::findFileData(system, gameId);
			if (game != nullptr)
			{
				bool localpaths = req.has_param("localpaths") && req.get_param_value("localpaths") == "true";
				res.set_content(HttpApi::ToJson(game, localpaths), "application/json");
				return;
			}
		}

		res.set_content("404 game not found", "text/html");
		res.status = 404;
	});

	mHttpServer->Get(R"(/systems/(/?.*))", [](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		std::string systemName = req.matches[1];
		SystemData* system = SystemData::getSystem(systemName);
		if (system != nullptr)
		{
			bool localpaths = req.has_param("localpaths") && req.get_param_value("localpaths") == "true";
			res.set_content(HttpApi::ToJson(system, localpaths), "application/json");
			return;
		}

		res.set_content("404 not found", "text/html");
		res.status = 404;
	});

	
#ifdef WIN32
	mHttpServer->Post("/launch-session", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isExternalApiAllowed(req, res)) return;
		ExternalLaunchSession session;
		if (!ExternalLaunchSession::parse(req.body, session))
		{
			res.status = 400;
			return;
		}
		auto window = mWindow;
		postExternalCommand(window, "launch-session", session.id, [window, session]() -> std::string
		{
			// UI-thread only. A consumed ID cannot launch twice in this ES process,
			// including after a cancelled dialog or a late retry after game exit.
			static std::set<std::string> used;
			if (session.epoch != Scripting::getEvents(0, "").epoch) return "epoch-changed";
			if (used.count(session.id)) return "session-consumed";
			if (window->isSleeping() || !ViewController::hasInstance()) return "frontend-not-ready";
			auto controller = ViewController::get();
			auto selection = controller->getExternalSelection();
			auto game = controller->settledExternalGame(selection);
			if (!game || !session.matchesSelection(selection))
				return "selection-changed";
			auto source = game->getSourceFileData();
			if (!source || source->isRemote() || source->getSystem()->hasPlatformId(PlatformIds::IMAGEVIEWER))
				return "unsupported-game";
			auto configured = source->getSystem()->getLaunchCommand(game->getEmulator(), game->getCore());
			configured = Utils::String::replace(configured, "%HOME%", Paths::getHomePath());
			SessionLauncherWin32 launcher;
			if (!SessionLauncherWin32::isExpectedCommand(configured) || !launcher.verify())
				return "launcher-unavailable";
			used.insert(session.id);
			LaunchGameOptions options;
			options.externalLaunchSession = session.id;
			controller->launch(game, options);
			return {};
		}, res);
	});
#endif

	mHttpServer->Post("/navigate", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isExternalApiAllowed(req, res))
			return;
		ExternalNavigationRequest target;
		if (!readNavigationRequest(req.body, target))
		{
			res.status = 400;
			return;
		}
		auto window = mWindow;
		const std::string id = target.path.empty() ? target.system : target.path;
		queueExternalCommand(window, "navigate", id, [window, target](const std::string& requestId) {
			ExternalNavigation::start(window, requestId, target);
		}, res);
	});

	mHttpServer->Post("/refreshgame", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isExternalApiAllowed(req, res))
			return;

		rapidjson::Document doc;
		if (req.body.size() > 16384 || doc.Parse(req.body.c_str()).HasParseError() || !doc.IsObject() ||
			!doc.HasMember("system") || !doc["system"].IsString() ||
			!doc.HasMember("path") || !doc["path"].IsString() ||
			(doc.HasMember("media") && !doc["media"].IsString()) ||
			(doc.HasMember("selectionSequence") && !doc["selectionSequence"].IsUint64()))
		{
			res.status = 400;
			return;
		}

		std::string systemName(doc["system"].GetString(), doc["system"].GetStringLength());
		std::string path(doc["path"].GetString(), doc["path"].GetStringLength());
		std::string media = doc.HasMember("media") ? std::string(doc["media"].GetString(), doc["media"].GetStringLength()) : "";
		uint64_t sequence = doc.HasMember("selectionSequence") ? doc["selectionSequence"].GetUint64() : 0;
		if (systemName.empty() || path.empty() || systemName.size() > 160 || path.size() > 8192 || media.size() > 80 ||
			systemName.find('\0') != std::string::npos || path.find('\0') != std::string::npos || media.find('\0') != std::string::npos)
		{
			res.status = 400;
			return;
		}

		postExternalCommand(mWindow, "refreshgame", path, [systemName, path, media, sequence]() -> std::string
		{
			if (!ViewController::hasInstance())
				return "frontend-not-ready";
			auto result = ViewController::get()->refreshExternalSelection(systemName, path, media, sequence);
			if (result.empty())
				Scripting::publishEvent("refresh-completed", { systemName, path, media });
			else
				Scripting::publishEvent("refresh-rejected", { systemName, path, result });
			return result;
		}, res);
	});

	mHttpServer->Get("/reloadgames", [this](const httplib::Request& req, httplib::Response& res)
	{	
		if (!isAllowed(req, res))
			return;

		Window* w = mWindow;
		mWindow->postToUiThread([w]()
		{
			GuiMenu::updateGameLists(w, false);
		});
	});

	mHttpServer->Get("/romm_sync", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (!Romm::RommConfig::load().isUsable())
		{
			res.set_content("RomM integration is not enabled or this device is not paired", "text/plain");
			res.status = 503;
			return;
		}

		bool full = req.has_param("full") && req.get_param_value("full") == "1";
		if (!Romm::RommSync::requestSync(full))
		{
			res.set_content("A RomM synchronization is already running", "text/plain");
			res.status = 409;
			return;
		}

		res.set_content("OK", "text/plain");
	});

	registerExternalSurface(*mHttpServer, mWindow, "panel", GuiExternalPanel::parseDefinition, GuiExternalPanel::parsePatch,
		GuiExternalPanel::open, GuiExternalPanel::patch, GuiExternalPanel::close);
	registerExternalSurface(*mHttpServer, mWindow, "overlay", ExternalOverlay::parseDefinition, ExternalOverlay::parsePatch,
		ExternalOverlay::open, ExternalOverlay::patch, ExternalOverlay::close);
	registerExternalSurface(*mHttpServer, mWindow, "scene", GuiExternalScene::parseDefinition, GuiExternalScene::parsePatch,
		GuiExternalScene::open, GuiExternalScene::patch, GuiExternalScene::close);

	mHttpServer->Post(R"(/scene/([A-Za-z0-9._-]+)/launch)", [this](const httplib::Request& req, httplib::Response& res) {
		if (!isExternalApiAllowed(req, res))
			return;
		const std::string id = req.matches[1];
		uint64_t instance = 0;
		if (!req.body.empty() || !GuiExternalPanel::validId(id) || !readExternalInstance(req, instance))
		{
			res.status = 400;
			return;
		}
		auto window = mWindow;
		postExternalCommand(window, "scene.launch", id, [=]() { return GuiExternalScene::launch(window, id, instance); }, res);
	});

	mHttpServer->Post("/theme-data", [this](const httplib::Request& req, httplib::Response& res) {
		if (!isExternalApiAllowed(req, res))
			return;
		ExternalThemeDataRequest data;
		if (!readExternalThemeData(req.body, data))
		{
			res.status = 400;
			return;
		}
		const auto subject = data.selectionSequence ? std::to_string(data.selectionSequence) : "global";
		postExternalCommand(mWindow, "theme-data", subject, [data]() -> std::string {
			if (!ViewController::hasInstance()) return "frontend-not-ready";
			return ViewController::get()->setExternalThemeData(data.values, data.selectionSequence);
		}, res);
	});

	mHttpServer->Post("/messagebox", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		auto msg = req.body;
		Window* w = mWindow;
		mWindow->postToUiThread([msg, w]() { w->pushGui(new GuiMsgBox(w, msg)); });
	});

	mHttpServer->Post("/notify", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		mWindow->displayNotificationMessage(req.body);
	});
	
	mHttpServer->Post("/storage/event", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/plain");
			res.status = 400;
			return;
		}

		std::string eventLine = req.body;
		Window* w = mWindow;
		
		mWindow->postToUiThread([w, eventLine]() { 
            w->processStorageRequest(eventLine); 
        });

        res.set_content("OK", "text/plain");
	});

	mHttpServer->Post("/launch", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		auto path = Utils::FileSystem::getAbsolutePath(req.body);

		for (auto system : SystemData::sSystemVector)
		{
			if (system->isCollection() || system->isGroupSystem() || !system->isGameSystem())
				continue;

			for (auto file : system->getRootFolder()->getFilesRecursive(GAME))
			{
				if (file->getFullPath() == path || file->getPath() == path)
				{
					Window* w = mWindow;
					mWindow->postToUiThread([w, file]() {
						w->cancelScreenSaver();
						// The HTTP launch did not select the game in the UI: notify selection hooks before launching.
						Scripting::fireEvent("game-selected", file->getSourceFileData()->getSystem()->getName(), file->getPath(), file->getName());
						ViewController::get()->launch(file);
					});
					return;
				}
			}
		}
	});

	mHttpServer->Post("/input", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		InputConfig* config = InputManager::getInstance()->getInputConfigByDevice(DEVICE_KEYBOARD);

		Input input;
		if (config == nullptr || !config->getInputByName(Utils::String::trim(req.body), &input))
		{
			res.set_content("400 bad request - unknown input", "text/plain");
			res.status = 400;
			return;
		}

		Window* w = mWindow;
		mWindow->postToUiThread([w, config, input]()
		{
			Input event = input;
			w->input(config, event);
			event.value = 0;
			w->input(config, event);
		});

		res.set_content("OK", "text/plain");
	});

	mHttpServer->Post(R"(/addgames/(/?.*))", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		std::string systemName = req.matches[1];

		bool deleteSystem = false;

		SystemData* system = SystemData::getSystem(systemName);		
		if (system == nullptr)
		{
			system = SystemData::loadSystem(systemName, false);
			if (system == nullptr)
			{
				res.set_content("404 System not found", "text/html");
				res.status = 404;
				return;
			}

			deleteSystem = true;
		}

		Utils::FileSystem::FileSystemCache::reset();
			
		std::unordered_map<std::string, FileData*> fileMap;
		fileMap[system->getRootFolder()->getPath()] = system->getRootFolder();
		for (auto file : system->getRootFolder()->getFilesRecursive(GAME | FOLDER))
			fileMap[file->getPath()] = file;

		auto fileList = loadGamelistFile(req.body, system, fileMap, SIZE_MAX, false);
		if (fileList.size() == 0)
		{
			res.set_content("204 No game added / updated", "text/html");
			res.status = 204;

			if (deleteSystem)
				delete system;

			return;
		}
	
		for (auto file : fileList)
			file->getMetadata().setDirty();

		for (auto file : system->getRootFolder()->getFilesRecursive(GAME))
			if (fileMap.find(file->getPath()) != fileMap.cend())
				file->getMetadata().setDirty();

		updateGamelist(system);

		if (deleteSystem)
		{		
			delete system;

			res.set_content("201 Game added. System not updated", "text/html");
			res.status = 201;

			Window* w = mWindow;
			mWindow->postToUiThread([w]() { GuiMenu::updateGameLists(w, false); });
		}
		else if (ViewController::hasInstance())
		{
			mWindow->postToUiThread([system]()
			{
				ViewController::get()->onFileChanged(system->getRootFolder(), FILE_METADATA_CHANGED); // Update root folder			
			});
		}

		res.set_content("OK", "text/html");
	});
	
	mHttpServer->Post(R"(/removegames/(/?.*))", [this](const httplib::Request& req, httplib::Response& res)
	{
		if (!isAllowed(req, res))
			return;

		if (req.body.empty())
		{
			res.set_content("400 bad request - body is missing", "text/html");
			res.status = 400;
			return;
		}

		auto systemName = req.matches[1];

		SystemData* system = SystemData::getSystem(systemName);
		if (system == nullptr)
		{
			res.set_content("404 not found", "text/html");
			res.status = 404;
			return;
		}

		std::unordered_map<std::string, FileData*> fileMap;
		fileMap[system->getRootFolder()->getPath()] = system->getRootFolder();
		for (auto file : system->getRootFolder()->getFilesRecursive(GAME | FOLDER))
			fileMap[file->getPath()] = file;

		auto fileList = loadGamelistFile(req.body, system, fileMap, SIZE_MAX, false);
		if (fileList.size() == 0)
		{
			res.set_content("204 No game removed", "text/html");
			res.status = 204;
			return;
		}

		std::vector<SystemData*> systems;
		systems.push_back(system);

		for (auto file : fileList)
		{
			removeFromGamelistRecovery(file);

			auto filePath = file->getPath();
			if (Utils::FileSystem::exists(filePath))
				Utils::FileSystem::removeFile(filePath);

			for (auto sys : SystemData::sSystemVector)
			{
				if (!sys->isCollection())
					continue;

				auto copy = sys->getRootFolder()->FindByPath(filePath);
				if (copy != nullptr)
				{
					sys->getRootFolder()->removeFromVirtualFolders(file);
					systems.push_back(sys);
				}
			}

			system->getRootFolder()->removeFromVirtualFolders(file);
			// delete file; intentionnal mem leak
		}

		if (ViewController::hasInstance())
		{
			mWindow->postToUiThread([systems]()
			{
				for (auto changedSystem : systems)
					ViewController::get()->onFileChanged(changedSystem->getRootFolder(), FILE_REMOVED); // Update root folder			
			});
		}
		
		res.set_content("OK", "text/html");
	});

	mHttpServer->Get(R"(/resources/(/?.*))", [](const httplib::Request& req, httplib::Response& res)  // (.*)
	{
		if (!isAllowed(req, res))
			return;

		std::string url = req.matches[1];
		auto data = ResourceManager::getInstance()->getFileData(":/" + url);
		if (data.ptr)
			res.set_content((char*)data.ptr.get(), data.length, getMimeType(url).c_str());
		else
		{
			res.set_content("404 not found", "text/html");
			res.status = 404;
			return;
		}
	});

	mHttpServer->Get(R"(/(/?.*))", [](const httplib::Request& req, httplib::Response& res)  // (.*)
	{
		if (!isAllowed(req, res))
			return;

		std::string url = req.matches[1];

		auto data = ResourceManager::getInstance()->getFileData(":/services/" + url);
		if (data.ptr)
			res.set_content((char*)data.ptr.get(), data.length, getMimeType(url).c_str());
		else 
		{
			res.set_content("404 not found", "text/html");
			res.status = 404;
			return;
		}
	});

	try
	{
		std::string ip = "127.0.0.1";

		if (Settings::getInstance()->getBool("PublicWebAccess"))
			ip = "0.0.0.0";

		mHttpServer->listen(ip.c_str(), 1234);
	}
	catch (...)
	{

	}
}
