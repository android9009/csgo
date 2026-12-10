#pragma once

#include <Windows.h>

// Self-update: makes sure Andromeda-CS2-Base.dll sits next to the injector and
// matches the build published in the repository (Build/ folder on GitHub).
class CUpdater
{
public:
	// Returns true when a usable dll exists at szDllPath afterwards.
	// Downloads the dll if it is missing, replaces it when the repository build is newer.
	// A failed update check still lets a pre-existing local dll through.
	static auto EnsureDll( const char* szDllPath ) -> bool;

private:
	struct RemoteInfo_t
	{
		const wchar_t* szBaseUrl = nullptr;
		char szVersion[ 64 ] = { 0 };
		char szSha256[ 65 ] = { 0 };
	};

	static auto FetchRemoteInfo( RemoteInfo_t& Info ) -> bool;
	static auto DownloadDll( const char* szDllPath , const RemoteInfo_t& Info ) -> bool;
	static auto Sha256File( const char* szFilePath , char* szOutHex65 ) -> bool;
};
