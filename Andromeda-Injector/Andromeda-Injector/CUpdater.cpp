#include "Main.h"

#include "CUpdater.h"

#include <bcrypt.h>
#include <winhttp.h>

#pragma comment( lib , "winhttp" )
#pragma comment( lib , "bcrypt" )

// The repository must stay public: raw.githubusercontent.com serves these without auth.
// Candidates are tried in order; keep at most one that actually holds the Build/ folder.
static const wchar_t* kRemoteBase[] =
{
	L"https://raw.githubusercontent.com/android9009/csgo/arena/16778710-csgo/Build/",
	L"https://raw.githubusercontent.com/android9009/csgo/main/Build/",
};

static const wchar_t* kVersionFileName = L"Andromeda-CS2-Base.version";
static const wchar_t* kRemoteDllName = L"Andromeda-CS2-Base.dll";

namespace
{
	struct HttpRequest_t
	{
		HINTERNET hSession = NULL;
		HINTERNET hConnect = NULL;
		HINTERNET hRequest = NULL;

		auto Open( const wchar_t* szUrl , DWORD* pdwStatusCode ) -> bool
		{
			URL_COMPONENTS Components = { sizeof( Components ) };
			wchar_t szHost[ 256 ] = { 0 };
			wchar_t szPath[ 1024 ] = { 0 };

			Components.lpszHostName = szHost;
			Components.dwHostNameLength = _countof( szHost );
			Components.lpszUrlPath = szPath;
			Components.dwUrlPathLength = _countof( szPath );

			if ( !WinHttpCrackUrl( szUrl , 0 , 0 , &Components ) )
				return false;

			hSession = WinHttpOpen( L"Andromeda-Injector/1.0" , WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY , WINHTTP_NO_PROXY_NAME , WINHTTP_NO_PROXY_BYPASS , 0 );

			if ( !hSession )
				return false;

			DWORD dwProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
			WinHttpSetOption( hSession , WINHTTP_OPTION_SECURE_PROTOCOLS , &dwProtocols , sizeof( dwProtocols ) );
			WinHttpSetTimeouts( hSession , 10000 , 10000 , 20000 , 20000 );

			hConnect = WinHttpConnect( hSession , szHost , Components.nPort , 0 );

			if ( !hConnect )
				return false;

			hRequest = WinHttpOpenRequest( hConnect , L"GET" , szPath , NULL , WINHTTP_NO_REFERER , WINHTTP_DEFAULT_ACCEPT_TYPES ,
				( Components.nScheme == INTERNET_SCHEME_HTTPS ) ? WINHTTP_FLAG_SECURE : 0 );

			if ( !hRequest )
				return false;

			if ( !WinHttpSendRequest( hRequest , WINHTTP_NO_ADDITIONAL_HEADERS , 0 , WINHTTP_NO_REQUEST_DATA , 0 , 0 , 0 ) ||
				!WinHttpReceiveResponse( hRequest , NULL ) )
				return false;

			DWORD dwStatus = 0;
			DWORD dwSize = sizeof( dwStatus );
			WinHttpQueryHeaders( hRequest , WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER , WINHTTP_HEADER_NAME_BY_INDEX , &dwStatus , &dwSize , WINHTTP_NO_HEADER_INDEX );

			*pdwStatusCode = dwStatus;
			return true;
		}

		auto Read( void* pBuf , DWORD dwBytes , DWORD* pdwRead ) -> bool
		{
			return WinHttpReadData( hRequest , pBuf , dwBytes , pdwRead ) != FALSE;
		}

		auto Close() -> void
		{
			if ( hRequest ) WinHttpCloseHandle( hRequest );
			if ( hConnect ) WinHttpCloseHandle( hConnect );
			if ( hSession ) WinHttpCloseHandle( hSession );

			hRequest = NULL;
			hConnect = NULL;
			hSession = NULL;
		}
	};
}

auto CUpdater::EnsureDll( const char* szDllPath ) -> bool
{
	char szLocalSha[ 65 ] = { 0 };
	bool bHaveLocal = GetFileAttributesA( szDllPath ) != INVALID_FILE_ATTRIBUTES;

	if ( bHaveLocal )
		DEV_LOG( "[updater] local dll found\n" );
	else
		DEV_LOG( "[updater] local dll missing\n" );

	if ( bHaveLocal && !Sha256File( szDllPath , szLocalSha ) )
	{
		DEV_LOG( "[updater] failed to hash local dll, re-downloading\n" );
		bHaveLocal = false;
	}

	RemoteInfo_t Remote;

	if ( !FetchRemoteInfo( Remote ) )
	{
		if ( bHaveLocal )
		{
			DEV_LOG( "[updater] update check failed, using local dll\n" );
			return true;
		}

		DEV_LOG( "[updater] no local dll and update check failed\n" );
		return false;
	}

	DEV_LOG( "[updater] remote build: %s\n" , Remote.szVersion );

	if ( bHaveLocal && _stricmp( szLocalSha , Remote.szSha256 ) == 0 )
	{
		DEV_LOG( "[updater] dll is up to date\n" );
		return true;
	}

	DEV_LOG( bHaveLocal ? "[updater] newer build available, updating\n" : "[updater] downloading dll\n" );

	if ( !DownloadDll( szDllPath , Remote ) )
	{
		if ( bHaveLocal )
		{
			DEV_LOG( "[updater] update failed, using local dll\n" );
			return true;
		}

		return false;
	}

	return true;
}

auto CUpdater::FetchRemoteInfo( RemoteInfo_t& Info ) -> bool
{
	for ( auto szBase : kRemoteBase )
	{
		wchar_t szUrl[ 1024 ] = { 0 };
		_snwprintf_s( szUrl , _TRUNCATE , L"%s%s" , szBase , kVersionFileName );

		HttpRequest_t Request;
		DWORD dwStatus = 0;

		if ( !Request.Open( szUrl , &dwStatus ) )
		{
			DEV_LOG( "[updater] version request failed (win32 %u)\n" , GetLastError() );
			Request.Close();
			continue;
		}

		if ( dwStatus != 200 )
		{
			DEV_LOG( "[updater] version request: http %u\n" , dwStatus );
			Request.Close();
			continue;
		}

		char szBody[ 4096 ] = { 0 };
		DWORD dwTotal = 0;

		for ( ;; )
		{
			DWORD dwRead = 0;

			if ( !Request.Read( szBody + dwTotal , sizeof( szBody ) - 1 - dwTotal , &dwRead ) )
				break;

			if ( dwRead == 0 )
				break;

			dwTotal += dwRead;

			if ( dwTotal >= sizeof( szBody ) - 1 )
				break;
		}

		Request.Close();

		const char* pVersion = strstr( szBody , "version=" );
		const char* pSha = strstr( szBody , "sha256=" );

		if ( !pVersion || !pSha )
			continue;

		pVersion += 8;
		pSha += 7;

		int i = 0;

		while ( pVersion[ i ] && pVersion[ i ] != '\r' && pVersion[ i ] != '\n' && i < 63 )
		{
			Info.szVersion[ i ] = pVersion[ i ];
			i++;
		}

		for ( i = 0; i < 64; i++ )
		{
			const char c = pSha[ i ];

			if ( !( ( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'f' ) || ( c >= 'A' && c <= 'F' ) ) )
				break;

			Info.szSha256[ i ] = c;
		}

		if ( i != 64 )
			continue;

		Info.szBaseUrl = szBase;
		return true;
	}

	return false;
}

auto CUpdater::DownloadDll( const char* szDllPath , const RemoteInfo_t& Info ) -> bool
{
	wchar_t szUrl[ 1024 ] = { 0 };
	_snwprintf_s( szUrl , _TRUNCATE , L"%s%s" , Info.szBaseUrl , kRemoteDllName );

	char szTempPath[ MAX_PATH + 8 ] = { 0 };
	_snprintf_s( szTempPath , _TRUNCATE , "%s.new" , szDllPath );

	HttpRequest_t Request;
	DWORD dwStatus = 0;

	if ( !Request.Open( szUrl , &dwStatus ) || dwStatus != 200 )
	{
		DEV_LOG( "[updater] dll download failed (http %u, win32 %u)\n" , dwStatus , GetLastError() );
		Request.Close();
		return false;
	}

	HANDLE hFile = CreateFileA( szTempPath , GENERIC_WRITE , 0 , NULL , CREATE_ALWAYS , FILE_ATTRIBUTE_NORMAL , NULL );

	if ( hFile == INVALID_HANDLE_VALUE )
	{
		DEV_LOG( "[updater] cannot create %s (win32 %u)\n" , szTempPath , GetLastError() );
		Request.Close();
		return false;
	}

	bool bWriteOk = true;

	for ( ;; )
	{
		UCHAR pBuffer[ 64 * 1024 ];
		DWORD dwRead = 0;

		if ( !Request.Read( pBuffer , sizeof( pBuffer ) , &dwRead ) )
		{
			bWriteOk = false;
			break;
		}

		if ( dwRead == 0 )
			break;

		DWORD dwWritten = 0;

		if ( !WriteFile( hFile , pBuffer , dwRead , &dwWritten , NULL ) || dwWritten != dwRead )
		{
			bWriteOk = false;
			break;
		}
	}

	CloseHandle( hFile );
	Request.Close();

	if ( !bWriteOk )
	{
		DEV_LOG( "[updater] dll download i/o error (win32 %u)\n" , GetLastError() );
		DeleteFileA( szTempPath );
		return false;
	}

	char szSha[ 65 ] = { 0 };

	if ( !Sha256File( szTempPath , szSha ) || _stricmp( szSha , Info.szSha256 ) != 0 )
	{
		DEV_LOG( "[updater] downloaded dll hash mismatch\n" );
		DeleteFileA( szTempPath );
		return false;
	}

	if ( !MoveFileExA( szTempPath , szDllPath , MOVEFILE_REPLACE_EXISTING ) )
	{
		DEV_LOG( "[updater] cannot replace dll (win32 %u)\n" , GetLastError() );
		DeleteFileA( szTempPath );
		return false;
	}

	DEV_LOG( "[updater] dll ready: %s\n" , Info.szVersion );
	return true;
}

auto CUpdater::Sha256File( const char* szFilePath , char* szOutHex65 ) -> bool
{
	HANDLE hFile = CreateFileA( szFilePath , GENERIC_READ , FILE_SHARE_READ , NULL , OPEN_EXISTING , FILE_ATTRIBUTE_NORMAL , NULL );

	if ( hFile == INVALID_HANDLE_VALUE )
		return false;

	BCRYPT_ALG_HANDLE hAlg = NULL;
	BCRYPT_HASH_HANDLE hHash = NULL;
	PUCHAR pHashObject = NULL;
	UCHAR pDigest[ 32 ] = { 0 };
	bool bOk = false;

	do
	{
		if ( !BCRYPT_SUCCESS( BCryptOpenAlgorithmProvider( &hAlg , BCRYPT_SHA256_ALGORITHM , NULL , 0 ) ) )
			break;

		DWORD dwObjectLength = 0;
		DWORD dwData = 0;

		if ( !BCRYPT_SUCCESS( BCryptGetProperty( hAlg , BCRYPT_OBJECT_LENGTH , (PUCHAR)&dwObjectLength , sizeof( dwObjectLength ) , &dwData , 0 ) ) )
			break;

		pHashObject = (PUCHAR)HeapAlloc( GetProcessHeap() , 0 , dwObjectLength );

		if ( !pHashObject )
			break;

		if ( !BCRYPT_SUCCESS( BCryptCreateHash( hAlg , &hHash , pHashObject , dwObjectLength , NULL , 0 , 0 ) ) )
			break;

		bool bReadOk = true;

		for ( ;; )
		{
			UCHAR pBuffer[ 64 * 1024 ];
			DWORD dwRead = 0;

			if ( !ReadFile( hFile , pBuffer , sizeof( pBuffer ) , &dwRead , NULL ) )
			{
				bReadOk = false;
				break;
			}

			if ( dwRead == 0 )
				break;

			if ( !BCRYPT_SUCCESS( BCryptHashData( hHash , pBuffer , dwRead , 0 ) ) )
			{
				bReadOk = false;
				break;
			}
		}

		if ( !bReadOk )
			break;

		if ( !BCRYPT_SUCCESS( BCryptFinishHash( hHash , pDigest , sizeof( pDigest ) , 0 ) ) )
			break;

		static const char kHex[] = "0123456789abcdef";

		for ( int i = 0; i < 32; i++ )
		{
			szOutHex65[ i * 2 ] = kHex[ pDigest[ i ] >> 4 ];
			szOutHex65[ i * 2 + 1 ] = kHex[ pDigest[ i ] & 0x0F ];
		}

		bOk = true;
	} while ( false );

	if ( hHash ) BCryptDestroyHash( hHash );
	if ( hAlg ) BCryptCloseAlgorithmProvider( hAlg , 0 );
	if ( pHashObject ) HeapFree( GetProcessHeap() , 0 , pHashObject );

	CloseHandle( hFile );

	return bOk;
}
