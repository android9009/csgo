/* loader.exe — установка/запуск/выгрузка/очистка службы MyRustDrv
 * и сквозной probe: статус цели → база GameAssembly.dll → чтение MZ.
 *
 * Команды:
 *   loader install | start | stop | delete | status | probe
 *
 * delete = stop + DeleteService (самоочистка следов службы).
 * MyRustDrv.sys должен лежать рядом с loader.exe.
 */
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>

#include "ioctl_shared.h"

static const wchar_t kService[] = L"MyRustDrv";
static const wchar_t kDriverFile[] = L"MyRustDrv.sys";
static const wchar_t kDevice[] = L"\\\\.\\MyRustDrv";

static void fail(const char* what)
{
    std::printf("%s failed: %lu\n", what, GetLastError());
}

/* полный путь к MyRustDrv.sys рядом с exe */
static bool driver_path(wchar_t* out, DWORD cap)
{
    DWORD n = GetModuleFileNameW(nullptr, out, cap);
    if (!n || n >= cap)
        return false;
    wchar_t* slash = wcsrchr(out, L'\\');
    if (!slash)
        return false;
    wcsncpy(slash + 1, kDriverFile, cap - (slash + 1 - out) - 1);
    return GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}

static bool svc_open(SC_HANDLE* scm, SC_HANDLE* svc, DWORD access)
{
    *scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!*scm) {
        fail("OpenSCManager (нужны права админа)");
        return false;
    }
    *svc = OpenServiceW(*scm, kService, access);
    if (!*svc) {
        fail("OpenService");
        CloseServiceHandle(*scm);
        return false;
    }
    return true;
}

static int cmd_install()
{
    wchar_t path[MAX_PATH]{};
    if (!driver_path(path, MAX_PATH)) {
        std::printf("MyRustDrv.sys не найден рядом с loader.exe\n");
        return 1;
    }
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) {
        fail("OpenSCManager");
        return 1;
    }
    SC_HANDLE svc = CreateServiceW(scm, kService, kService,
                                   SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                                   SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE,
                                   path, nullptr, nullptr, nullptr, nullptr,
                                   nullptr);
    if (!svc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_EXISTS) {
            std::printf("служба уже установлена\n");
            CloseServiceHandle(scm);
            return 0;
        }
        std::printf("CreateService failed: %lu\n", err);
        CloseServiceHandle(scm);
        return 1;
    }
    std::printf("служба установлена: %ls\n", path);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static int cmd_start()
{
    SC_HANDLE scm, svc;
    if (!svc_open(&scm, &svc, SERVICE_START | SERVICE_QUERY_STATUS))
        return 1;
    if (!StartServiceW(svc, 0, nullptr)) {
        DWORD err = GetLastError();
        if (err != ERROR_SERVICE_ALREADY_RUNNING) {
            std::printf("StartService failed: %lu (0x%08lX) — "
                        "проверь подпись/загрузку (testsigning?)\n", err, err);
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 1;
        }
    }
    std::printf("драйвер запущен\n");
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static int cmd_stop()
{
    SC_HANDLE scm, svc;
    if (!svc_open(&scm, &svc, SERVICE_STOP | SERVICE_QUERY_STATUS))
        return 1;
    SERVICE_STATUS ss{};
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss)) {
        DWORD err = GetLastError();
        if (err != ERROR_SERVICE_NOT_ACTIVE) {
            fail("ControlService(STOP)");
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 1;
        }
    }
    std::printf("драйвер остановлен\n");
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static int cmd_delete()
{
    cmd_stop();
    SC_HANDLE scm, svc;
    if (!svc_open(&scm, &svc, DELETE | SERVICE_STOP))
        return 1;
    if (!DeleteService(svc)) {
        fail("DeleteService");
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 1;
    }
    std::printf("служба удалена (самоочистка)\n");
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static int cmd_status()
{
    SC_HANDLE scm, svc;
    if (!svc_open(&scm, &svc, SERVICE_QUERY_STATUS))
        return 1;
    SERVICE_STATUS_PROCESS ssp{};
    DWORD needed = 0;
    if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
                              (LPBYTE)&ssp, sizeof(ssp), &needed)) {
        fail("QueryServiceStatusEx");
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 1;
    }
    static const char* names[] = {"STOPPED", "START_PENDING", "STOP_PENDING",
                                 "RUNNING", "CONTINUE_PENDING", "PAUSE_PENDING",
                                 "PAUSED"};
    const char* n = (ssp.dwCurrentState >= 1 && ssp.dwCurrentState <= 7)
                        ? names[ssp.dwCurrentState - 1]
                        : "?";
    std::printf("служба: %s (state=%lu)\n", n, ssp.dwCurrentState);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return ssp.dwCurrentState == SERVICE_RUNNING ? 0 : 1;
}

static DWORD find_pid()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (lstrcmpiW(pe.szExeFile, L"RustClient.exe") == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

/* сквозной тест: статус → база GameAssembly.dll → чтение MZ */
static int cmd_probe()
{
    HANDLE drv = CreateFileW(kDevice, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (drv == INVALID_HANDLE_VALUE) {
        fail("CreateFile \\\\.\\MyRustDrv (драйвер запущен? install+start)");
        return 1;
    }

    DWORD pid = find_pid();
    if (!pid) {
        std::printf("RustClient.exe не запущен\n");
        CloseHandle(drv);
        return 1;
    }
    std::printf("pid = %lu\n", pid);

    MYRUST_STATUS_RESP st{pid, 0};
    DWORD got = 0;
    if (!DeviceIoControl(drv, MYRUST_IOCTL_STATUS, &st, sizeof(st),
                         &st, sizeof(st), &got, nullptr)) {
        fail("IOCTL_STATUS");
        CloseHandle(drv);
        return 1;
    }
    std::printf("цель RustClient.exe: %s\n", st.ImageOk ? "OK" : "ОТКАЗАНА");
    if (!st.ImageOk) {
        CloseHandle(drv);
        return 1;
    }

    MYRUST_BASE_REQ br{};
    br.Pid = pid;
    br.NameLen = 17; /* L"GameAssembly.dll" =17 символов */
    for (int i = 0; i < 17; ++i)
        br.Name[i] = (unsigned short)L"GameAssembly.dll"[i];
    if (!DeviceIoControl(drv, MYRUST_IOCTL_BASE, &br, sizeof(br),
                         &br, sizeof(br), &got, nullptr)) {
        fail("IOCTL_BASE");
        CloseHandle(drv);
        return 1;
    }
    std::printf("GameAssembly.dll base = 0x%llX\n", br.Address);
    if (!br.Address) {
        CloseHandle(drv);
        return 1;
    }

    struct {
        MYRUST_RW_REQ req;
        unsigned char data[2];
    } rd{};
    rd.req.Address = br.Address;
    rd.req.Pid = pid;
    rd.req.Size = 2;
    if (!DeviceIoControl(drv, MYRUST_IOCTL_READ, &rd.req, sizeof(rd.req),
                         rd.data, 2, &got, nullptr) || got != 2) {
        fail("IOCTL_READ");
        CloseHandle(drv);
        return 1;
    }
    std::printf("чтение базы: %02X %02X (%s)\n", rd.data[0], rd.data[1],
                (rd.data[0] == 'M' && rd.data[1] == 'Z') ? "MZ ✓" : "не MZ!");
    CloseHandle(drv);
    return (rd.data[0] == 'M' && rd.data[1] == 'Z') ? 0 : 1;
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::printf("usage: loader install|start|stop|delete|status|probe\n");
        return 2;
    }
    const char* c = argv[1];
    if (!std::strcmp(c, "install")) return cmd_install();
    if (!std::strcmp(c, "start"))    return cmd_start();
    if (!std::strcmp(c, "stop"))     return cmd_stop();
    if (!std::strcmp(c, "delete"))   return cmd_delete();
    if (!std::strcmp(c, "status"))   return cmd_status();
    if (!std::strcmp(c, "probe"))    return cmd_probe();
    std::printf("unknown command: %s\n", c);
    return 2;
}
