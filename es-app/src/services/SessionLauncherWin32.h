#pragma once

#ifdef WIN32
#include "Paths.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"
#include <windows.h>
#include <wincrypt.h>

// Pin the paired launcher while its launch command runs. Old executables ignore
// the new argument, so only the binary matching the packaged digest may run.
class SessionLauncherWin32
{
public:
	SessionLauncherWin32() = default;
	SessionLauncherWin32(const SessionLauncherWin32&) = delete;
	SessionLauncherWin32& operator=(const SessionLauncherWin32&) = delete;
	~SessionLauncherWin32() { if (mFile != INVALID_HANDLE_VALUE) CloseHandle(mFile); }

	static bool isExpectedCommand(const std::string& command)
	{
		if (Utils::String::trim(command).empty()) return false;
		std::string exe, args;
		Utils::FileSystem::splitCommand(command, &exe, &args);
		if (!Utils::FileSystem::isAbsolute(exe) || exe.find('%') != std::string::npos ||
			Utils::String::toLower(args).find("-launchsession") != std::string::npos)
			return false;
		auto actual = Utils::String::convertToWideString(Utils::FileSystem::getPreferredPath(exe));
		auto expected = fileName("emulatorLauncher.exe");
		return CompareStringOrdinal(actual.c_str(), -1, expected.c_str(), -1, TRUE) == CSTR_EQUAL;
	}

	bool verify()
	{
		return verify(fileName("emulatorLauncher.exe"), fileName("emulatorLauncher.session-v1.sha256"));
	}

	bool verify(const std::wstring& executable, const std::wstring& markerPath)
	{
		auto marker = CreateFileW(markerPath.c_str(), GENERIC_READ,
			FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (marker == INVALID_HANDLE_VALUE) return false;
		char bytes[96];
		DWORD count = 0;
		bool read = ReadFile(marker, bytes, sizeof(bytes), &count, nullptr) && count < sizeof(bytes);
		CloseHandle(marker);
		if (!read) return false;
		std::string expected(bytes, count);
		auto first = expected.find_first_not_of(" \t\r\n");
		if (first == std::string::npos) return false;
		expected = expected.substr(first, expected.find_last_not_of(" \t\r\n") - first + 1);
		for (char& c : expected)
			if (c >= 'A' && c <= 'F') c += 'a' - 'A';
		if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdef") != std::string::npos)
			return false;

		mFile = CreateFileW(executable.c_str(), GENERIC_READ,
			FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
		if (mFile == INVALID_HANDLE_VALUE) return false;
		HCRYPTPROV provider = 0;
		if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
			return false;
		HCRYPTHASH hash = 0;
		bool ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != FALSE;
		BYTE buffer[16384];
		while (ok)
		{
			ok = ReadFile(mFile, buffer, sizeof(buffer), &count, nullptr) != FALSE;
			if (!ok || !count) break;
			ok = CryptHashData(hash, buffer, count, 0) != FALSE;
		}
		BYTE digest[32];
		DWORD size = sizeof(digest);
		ok = ok && CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0) && size == sizeof(digest);
		if (hash) CryptDestroyHash(hash);
		CryptReleaseContext(provider, 0);
		if (!ok) return false;
		const char hex[] = "0123456789abcdef";
		for (size_t i = 0; i < sizeof(digest); ++i)
			if (hex[digest[i] >> 4] != expected[2*i] || hex[digest[i] & 15] != expected[2*i+1])
				return false;
		return true;
	}
private:
	HANDLE mFile = INVALID_HANDLE_VALUE;
	static std::wstring fileName(const std::string& name)
	{
		return Utils::String::convertToWideString(Utils::FileSystem::getPreferredPath(
			Utils::FileSystem::combine(Paths::getExePath(), name)));
	}
};
#endif
