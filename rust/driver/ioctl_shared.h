#pragma once
/* Общий протокол MyRustDrv: usermode (discord.exe / yandex.exe) <-> ядро.
   Заголовок компилируется и в WDK/mingw-ddk (kernel), и в usermode. */

#ifndef CTL_CODE
#define CTL_CODE(DeviceType, Function, Method, Access) \
    (((DeviceType) << 16) | ((Access) << 14) | ((Function) << 2) | (Method))
#endif
#ifndef FILE_DEVICE_UNKNOWN
#define FILE_DEVICE_UNKNOWN 0x00000022
#endif
#ifndef METHOD_BUFFERED
#define METHOD_BUFFERED 0
#endif
#ifndef FILE_ANY_ACCESS
#define FILE_ANY_ACCESS 0
#endif

#define MYRUST_IOCTL_READ   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MYRUST_IOCTL_WRITE  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MYRUST_IOCTL_BASE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MYRUST_IOCTL_STATUS CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define MYRUST_MAX_RW 0x100000u /* 1 МБ на операцию */
#define MYRUST_NAME_MAX 64      /* символов имени модуля */

#pragma pack(push, 8)
typedef struct _MYRUST_RW_REQ {
    unsigned long long Address; /* in: адрес в процессе */
    unsigned int        Pid;    /* in: целевой процесс */
    unsigned int        Size;   /* in: размер байт */
    /* WRITE: данные (Size байт) идут сразу после структуры;
       READ:  заголовок — ввод, Size байт — вывод в тот же буфер */
} MYRUST_RW_REQ;

typedef struct _MYRUST_BASE_REQ {
    unsigned long long Address;  /* out: база модуля (0 — не найден) */
    unsigned int       Pid;      /* in */
    unsigned int       NameLen;  /* in: длина Name в символах (без NUL) */
    unsigned short     Name[MYRUST_NAME_MAX]; /* in: имя модуля (ASCII/UTF-16) */
} MYRUST_BASE_REQ;

typedef struct _MYRUST_STATUS_RESP {
    unsigned int Pid;      /* in/out */
    unsigned int ImageOk;  /* out:1 = процесс существует и это RustClient.exe */
} MYRUST_STATUS_RESP;
#pragma pack(pop)
