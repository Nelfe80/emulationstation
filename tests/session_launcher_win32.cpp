// Run in a temporary working directory on Windows.
#include "services/SessionLauncherWin32.h"
#include <cassert>
#include <fstream>

int main()
{
	const wchar_t* exe = L"paired.txt";
	const wchar_t* marker = L"paired.sha256";
	auto write = [](const char* file, const char* data) { std::ofstream(file, std::ios::binary) << data; };
	write("paired.txt", "abc");
	assert(!SessionLauncherWin32().verify(exe, marker));
	write("paired.sha256", "0000");
	assert(!SessionLauncherWin32().verify(exe, marker));
	write("paired.sha256", " BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD\r\n");
	{
		SessionLauncherWin32 pinned;
		assert(pinned.verify(exe, marker));
		assert(!DeleteFileW(exe));
		std::ofstream replacement("paired.txt", std::ios::binary);
		assert(!replacement.is_open());
	}
	write("paired.txt", "new bytes");
	assert(!SessionLauncherWin32().verify(exe, marker));
	assert(DeleteFileW(exe));
	assert(DeleteFileW(marker));
}
