#include <intrin.h>

#include "internal_fixes.h"
#include "HookFn.h"
#include "token.h"
#include <cstdlib>
#include <string>
#include <string_view>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

static HINTERNET hSession = NULL;
static HINTERNET hConnection = NULL;

void __fastcall GetSerial(void* ecx, void* edx, std::string& out, void* request)
{
    (void)ecx;
    (void)edx;
    (void)request;
    new (&out) std::string("g6w/cgN2AuDsLw3xrzboM1kbkLy+osvg0Y/j0LJnQf04GHbV8s5V4yReEk1mh3ZA2G72fHG3oOh7zlGEfR1nKw717WiwRwsrgSDfJtaTQz14VDDkayLBNV1DaT/qSyx8Frg1nXU0crRu1P/G+EPvH6nWNPYLZdUMIeqVCToEFhJnqiuRoAyypjFNiKnLEMiy5j2YvBcLCOC8yC3FPt/GGsvUldBqkmQGkBjIsXsSkut05txVxq7VDx1i9adKE4zalTzNHr0Vtd6DTr8aeH8NYHWPGWAsnTBkZlkNuRuhBTtgRTcIKxzGATTN4k8/JaXCpxri7IqsylvZgXQw+5zldLjAHqcAWw3OD5iQn8DtOoon+DrHm3k3FY6wIrCM1FzTdjAIcTvXSiWOURHiwA4sJ8ExR4dyBZMydo8aBAYjrRxcD9oDa/VVJT4cZfDkyWvRjI3WMyEajF2JhiGcjpjztmD8fyt9C16VXwLfoYuJnrX1/Dv8SZfCU6U2UhwJlxO5mkg+/IctveCdxy8IIiXTKwA5vmiEpXRuUu17SCdmJhFLZ+Jr6cTmrob4exSEggGRk6BTaVomOq4I6IpkVUBIUVup+4JvWFseL5UkPOQqHIO5Rxnj1jY+PjAWFPeeXSZsP8/ceEnX8J13tfb7PAqRSrpQ1Wv/y+OjaqMoPg9PiRE=");
}

void __fastcall MakeRequest(void* ecx, void* edx, std::string& out, std::string_view route, int _, int __)
{
    (void)ecx;
    (void)edx;
    (void)_;
    (void)__;

    new (&out) std::string("");

    if (!hConnection || route.empty())
        return;

    int size_needed = MultiByteToWideChar(CP_UTF8, 0, route.data(), static_cast<int>(route.size()), NULL, 0);
    if (size_needed <= 0)
        return;

    wchar_t* wroute = static_cast<wchar_t*>(malloc(static_cast<size_t>(size_needed + 1) * sizeof(wchar_t)));
    if (!wroute)
        return;

    MultiByteToWideChar(CP_UTF8, 0, route.data(), static_cast<int>(route.size()), wroute, size_needed);
    wroute[size_needed] = L'\0';

    HINTERNET hRequest = WinHttpOpenRequest(hConnection, L"GET", wroute, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    free(wroute);

    if (hRequest)
    {
        // Explicit timeouts so a stalled HTTP request can never freeze CS:GO's main thread.
        WinHttpSetTimeouts(hRequest, 1500, 1500, 2000, 3000);
        if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, NULL))
        {
            DWORD dwSize = 0;
            DWORD dwDownloaded = 0;

            do
            {
                dwSize = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &dwSize) || dwSize == 0)
                    break;

                size_t oldSize = out.size();
                out.resize(oldSize + dwSize);

                if (!WinHttpReadData(hRequest, &out[oldSize], dwSize, &dwDownloaded))
                {
                    out.resize(oldSize);
                    break;
                }

                if (dwDownloaded < dwSize)
                    out.resize(oldSize + dwDownloaded);
            } while (dwSize > 0);
        }
        WinHttpCloseHandle(hRequest);
    }
}

void hijack_requestor()
{
    hSession = WinHttpOpen(L"NLR/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (hSession)
        hConnection = WinHttpConnect(hSession, L"127.0.0.1", 30031, 0);
    HookFn(reinterpret_cast<PVOID>(0x41BC78E0), GetSerial, 0);
    HookFn(reinterpret_cast<PVOID>(0x41BC98E0), MakeRequest, 0);
}
