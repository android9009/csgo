/* MyRustDrv — минимальный WDM-драйвер проекта mmallocate.
 *
 * Назначение: чтение/запись памяти процесса RustClient.exe и поиск базы
 * модуля без открытого handle'а с PROCESS_VM_READ (внешний чит держит
 * только хэндл устройства).
 *
 * Сборка:
 *   - WDK (Visual Studio, driver.vcxproj) — штатный путь на Windows;
 *   - zig + mingw-w64 ddk (build.sh) — Linux/CI, тот же исходник.
 *
 * Дизайн: без пула (всё через IRP SystemBuffer), все копирования —
 * через MmCopyVirtualMemory (сам обрабатывает невалидные адреса,
 * SEH не нужен), PEB/LDR обходится чтением по 8 байт из целевого
 * адресного пространства (никакого attach). IOCTL-обработчики —
 * PASSIVE_LEVEL (DeviceIoControl).
 */
#include <ntddk.h>
#include "ioctl_shared.h"

#define DEVICE_NAME  L"\\Device\\MyRustDrv"
#define SYMLINK_NAME L"\\DosDevices\\MyRustDrv"
#define TARGET_IMAGE "RustClient.exe" /* ограничение области применения */

/* Экспорты ntoskrnl, не описанные в публичном ntddk: */
NTKERNELAPI NTSTATUS NTAPI MmCopyVirtualMemory(
    PEPROCESS SourceProcess, PVOID SourceAddress,
    PEPROCESS TargetProcess, PVOID TargetAddress,
    SIZE_T BufferSize, KPROCESSOR_MODE PreviousMode,
    PSIZE_T ReturnSize);
NTKERNELAPI NTSTATUS NTAPI PsLookupProcessByProcessId(
    HANDLE ProcessId, PEPROCESS* Process);
NTKERNELAPI char* PsGetProcessImageFileName(PEPROCESS Process);
NTKERNELAPI PVOID PsGetProcessPeb(PEPROCESS Process);

/* ---------- вспомогательные (freestanding, без CRT) ---------- */

static void kmemcpy(void* dst, const void* src, unsigned long n)
{
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    while (n--) *d++ = *s++;
}

static int kascii_eq_ci(const char* a, const char* b)
{
    for (; *a && *b; ++a, ++b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return *a == 0 && *b == 0;
}

static int kwide_eq_ci(const unsigned short* a, unsigned long alen,
                       const unsigned short* b, unsigned long blen)
{
    unsigned long i;
    if (alen != blen) return 0;
    for (i = 0; i < alen; ++i) {
        unsigned short ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned short)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned short)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return 1;
}

static int valid_user_addr(unsigned long long a)
{
    return a >= 0x10000ULL && a < 0x7FFFFFFFFFFFULL;
}

/* Цель: только RustClient.exe (ps → image name → сравнение). */
static PEPROCESS target_process(unsigned int pid)
{
    PEPROCESS proc = NULL;
    char* img;
    if (!pid)
        return NULL;
    if (!NT_SUCCESS(PsLookupProcessByProcessId((HANDLE)(ULONG_PTR)pid, &proc)))
        return NULL;
    img = PsGetProcessImageFileName(proc);
    if (!img || !kascii_eq_ci(img, TARGET_IMAGE)) {
        ObDereferenceObject(proc);
        return NULL;
    }
    return proc;
}

/* Копирование из целевого процесса (или в него) через MmCopyVirtualMemory. */
static NTSTATUS copy_from_target(PEPROCESS proc, unsigned long long addr,
                                 void* dst, unsigned long size)
{
    SIZE_T got = 0;
    NTSTATUS s = MmCopyVirtualMemory(proc, (PVOID)(ULONG_PTR)addr,
                                     PsGetCurrentProcess(), dst, size,
                                     KernelMode, &got);
    return (NT_SUCCESS(s) && got == (SIZE_T)size) ? STATUS_SUCCESS
                                                  : STATUS_PARTIAL_COPY;
}

static NTSTATUS copy_to_target(PEPROCESS proc, unsigned long long addr,
                               const void* src, unsigned long size)
{
    SIZE_T got = 0;
    NTSTATUS s = MmCopyVirtualMemory(PsGetCurrentProcess(), (PVOID)src,
                                     proc, (PVOID)(ULONG_PTR)addr, size,
                                     KernelMode, &got);
    return (NT_SUCCESS(s) && got == (SIZE_T)size) ? STATUS_SUCCESS
                                                  : STATUS_PARTIAL_COPY;
}

/* ---------- IOCTL: база модуля (обход PEB → Ldr → InLoadOrder) ----------
   x64-оффсеты, стабильные с Win7: PEB.Ldr=+0x18, PEB_LDR_DATA.
   InLoadOrderModuleList=+0x10, LDR_DATA_TABLE_ENTRY: DllBase=+0x30,
   BaseDllName(UNICODE_STRING)=+0x58. Все чтения — из целевого
   пространства по 8/16 байт через MmCopyVirtualMemory (без attach). */

#define PEB_LDR_OFFSET        0x18
#define LDR_INLOAD_OFFSET     0x10
#define LDR_ENTRY_DLLBASE     0x30
#define LDR_ENTRY_BASEDLLNAME 0x58

static NTSTATUS module_base(PEPROCESS proc, const unsigned short* name,
                            unsigned long name_len, unsigned long long* out)
{
    unsigned long long peb = 0, ldr = 0, head = 0, cur = 0;
    NTSTATUS s;
    int steps;

    *out = 0;
    peb = (unsigned long long)(ULONG_PTR)PsGetProcessPeb(proc);
    if (!peb)
        return STATUS_NOT_FOUND;

    s = copy_from_target(proc, peb + PEB_LDR_OFFSET, &ldr, sizeof(ldr));
    if (!NT_SUCCESS(s) || !ldr)
        return STATUS_NOT_FOUND;
    s = copy_from_target(proc, ldr + LDR_INLOAD_OFFSET, &head, sizeof(head));
    if (!NT_SUCCESS(s) || !head)
        return STATUS_NOT_FOUND;

    cur = head;
    for (steps = 0; steps < 512; ++steps) {
        unsigned long long entry, next = 0, dllbase = 0;
        unsigned short us[16];
        unsigned long long buf_ptr = 0;
        unsigned short len = 0, mlen = 0;
        UNICODE_STRING bn;

        if (cur == head)
            break;
        entry = cur; /* InLoadOrderLinks @0x0 */
        s = copy_from_target(proc, entry, &next, sizeof(next));
        if (!NT_SUCCESS(s) || !next)
            break;

        /* BaseDllName = UNICODE_STRING @+0x58 (16 байт) */
        s = copy_from_target(proc, entry + LDR_ENTRY_BASEDLLNAME, &bn,
                             sizeof(bn));
        if (NT_SUCCESS(s) && bn.Buffer && bn.Length &&
            bn.Length <= sizeof(us)) {
            s = copy_from_target(proc, (unsigned long long)(ULONG_PTR)bn.Buffer,
                                 us, bn.Length);
            if (NT_SUCCESS(s)) {
                len = bn.Length / sizeof(unsigned short);
                if (kwide_eq_ci(us, len, name, name_len)) {
                    s = copy_from_target(proc, entry + LDR_ENTRY_DLLBASE,
                                         &dllbase, sizeof(dllbase));
                    if (NT_SUCCESS(s) && dllbase) {
                        *out = dllbase;
                        return STATUS_SUCCESS;
                    }
                }
            }
        }
        (void)mlen; (void)buf_ptr;
        cur = next;
    }
    return STATUS_NOT_FOUND;
}

/* ---------- диспетчер IOCTL ---------- */

static NTSTATUS handle_read(PIRP irp, PIO_STACK_LOCATION st, PVOID buf)
{
    MYRUST_RW_REQ req;
    PEPROCESS proc;
    NTSTATUS s;
    ULONG out_len = st->Parameters.DeviceIoControl.OutputBufferLength;

    if (out_len < sizeof(MYRUST_RW_REQ))
        return STATUS_BUFFER_TOO_SMALL;
    kmemcpy(&req, buf, sizeof(req));
    if (!req.Size || req.Size > MYRUST_MAX_RW || out_len < req.Size)
        return STATUS_INVALID_PARAMETER;
    if (!valid_user_addr(req.Address))
        return STATUS_INVALID_PARAMETER;

    proc = target_process(req.Pid);
    if (!proc)
        return STATUS_NOT_FOUND;

    s = copy_from_target(proc, req.Address, buf, req.Size);
    ObDereferenceObject(proc);
    if (NT_SUCCESS(s))
        irp->IoStatus.Information = req.Size;
    return s;
}

static NTSTATUS handle_write(PIRP irp, PIO_STACK_LOCATION st, PVOID buf)
{
    MYRUST_RW_REQ req;
    PEPROCESS proc;
    NTSTATUS s;
    ULONG in_len = st->Parameters.DeviceIoControl.InputBufferLength;

    if (in_len < sizeof(MYRUST_RW_REQ))
        return STATUS_BUFFER_TOO_SMALL;
    kmemcpy(&req, buf, sizeof(req));
    if (!req.Size || req.Size > MYRUST_MAX_RW ||
        in_len < sizeof(MYRUST_RW_REQ) + req.Size)
        return STATUS_INVALID_PARAMETER;
    if (!valid_user_addr(req.Address))
        return STATUS_INVALID_PARAMETER;

    proc = target_process(req.Pid);
    if (!proc)
        return STATUS_NOT_FOUND;

    s = copy_to_target(proc, req.Address,
                       (const unsigned char*)buf + sizeof(MYRUST_RW_REQ),
                       req.Size);
    ObDereferenceObject(proc);
    if (NT_SUCCESS(s))
        irp->IoStatus.Information = sizeof(MYRUST_RW_REQ);
    return s;
}

static NTSTATUS handle_base(PIRP irp, PIO_STACK_LOCATION st, PVOID buf)
{
    MYRUST_BASE_REQ req;
    PEPROCESS proc;
    NTSTATUS s;
    unsigned long long base = 0;
    unsigned long name_len;

    if (st->Parameters.DeviceIoControl.InputBufferLength < sizeof(MYRUST_BASE_REQ) ||
        st->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MYRUST_BASE_REQ))
        return STATUS_BUFFER_TOO_SMALL;
    kmemcpy(&req, buf, sizeof(req));
    name_len = req.NameLen;
    if (!name_len || name_len >= MYRUST_NAME_MAX)
        return STATUS_INVALID_PARAMETER;

    proc = target_process(req.Pid);
    if (!proc)
        return STATUS_NOT_FOUND;

    s = module_base(proc, req.Name, name_len, &base);
    ObDereferenceObject(proc);
    if (!NT_SUCCESS(s))
        return s;

    req.Address = base;
    kmemcpy(buf, &req, sizeof(req));
    irp->IoStatus.Information = sizeof(MYRUST_BASE_REQ);
    return STATUS_SUCCESS;
}

static NTSTATUS handle_status(PIRP irp, PIO_STACK_LOCATION st, PVOID buf)
{
    MYRUST_STATUS_RESP resp;
    PEPROCESS proc;

    if (st->Parameters.DeviceIoControl.InputBufferLength < sizeof(resp))
        return STATUS_BUFFER_TOO_SMALL;
    kmemcpy(&resp, buf, sizeof(resp));
    resp.ImageOk = 0;
    proc = target_process(resp.Pid);
    if (proc) {
        resp.ImageOk = 1;
        ObDereferenceObject(proc);
    }
    kmemcpy(buf, &resp, sizeof(resp));
    irp->IoStatus.Information = sizeof(resp);
    return STATUS_SUCCESS;
}

static NTSTATUS dispatch_device_control(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION st = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s = STATUS_INVALID_DEVICE_REQUEST;
    PVOID buf = irp->AssociatedIrp.SystemBuffer;

    UNREFERENCED_PARAMETER(device);

    if (!buf)
        s = STATUS_INVALID_PARAMETER;
    else {
        switch (st->Parameters.DeviceIoControl.IoControlCode) {
        case MYRUST_IOCTL_READ:   s = handle_read(irp, st, buf); break;
        case MYRUST_IOCTL_WRITE:  s = handle_write(irp, st, buf); break;
        case MYRUST_IOCTL_BASE:   s = handle_base(irp, st, buf); break;
        case MYRUST_IOCTL_STATUS: s = handle_status(irp, st, buf); break;
        default: break;
        }
    }

    irp->IoStatus.Status = s;
    if (!NT_SUCCESS(s))
        irp->IoStatus.Information = 0;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return s;
}

static NTSTATUS dispatch_success(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS dispatch_invalid(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);
    irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
    irp->IoStatus.Information = 0;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_INVALID_DEVICE_REQUEST;
}

static void driver_unload(PDRIVER_OBJECT driver)
{
    UNICODE_STRING symlink;
    RtlInitUnicodeString(&symlink, SYMLINK_NAME);
    IoDeleteSymbolicLink(&symlink);
    if (driver->DeviceObject)
        IoDeleteDevice(driver->DeviceObject);
    DbgPrint("MyRustDrv: unloaded\n");
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry_path)
{
    UNICODE_STRING dev_name, symlink;
    NTSTATUS s;
    int i;

    UNREFERENCED_PARAMETER(registry_path);

    RtlInitUnicodeString(&dev_name, DEVICE_NAME);
    RtlInitUnicodeString(&symlink, SYMLINK_NAME);

    s = IoCreateDevice(driver, 0, &dev_name, FILE_DEVICE_UNKNOWN,
                       FILE_DEVICE_SECURE_OPEN, FALSE, &driver->DeviceObject);
    if (!NT_SUCCESS(s))
        return s;

    s = IoCreateSymbolicLink(&symlink, &dev_name);
    if (!NT_SUCCESS(s)) {
        IoDeleteDevice(driver->DeviceObject);
        return s;
    }

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i)
        driver->MajorFunction[i] = dispatch_invalid;
    driver->MajorFunction[IRP_MJ_CREATE] = dispatch_success;
    driver->MajorFunction[IRP_MJ_CLOSE] = dispatch_success;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = dispatch_device_control;
    driver->DriverUnload = driver_unload;

    DbgPrint("MyRustDrv: loaded (target=%s)\n", TARGET_IMAGE);
    return STATUS_SUCCESS;
}
