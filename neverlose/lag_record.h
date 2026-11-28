#ifndef NEVERLOSE_LAG_RECORD_H
#define NEVERLOSE_LAG_RECORD_H

#include <cstdint>

// ---------------------------------------------------------------------------
//  KALOLOSE :: own lag record engine
//
//  Не берём алгоритм из NL-дампа (он битый) — здесь своя валидация и свой выбор:
//
//    * окно unlag считается от server_tick, а не «возраст <= 64 тика»;
//    * запись обязана иметь валидный lagcomp-флаг;
//    * origin/velocity должны быть согласованы между соседними записями;
//    * скачок duck_amount (смена хитбоксов) — отдельный reject;
//    * simtime должен монотонно убывать с возрастом записи;
//    * выбор детерминированный: самая свежая прошедшая запись + гистерезис
//      (пока прошлая жива — не дёргаем), а не «score-лотерея».
//
//  Плюс два проверенных патча: preserve valid records и skip break distance.
//  Все патчи с сохранением оригинальных байт и откатом.
// ---------------------------------------------------------------------------

enum class lag_fallback : int
{
    none   = 0,  // ничего не выбрали -> не трогаем (безопасный скип)
    newest = 1,  // грубо: самая свежая запись, даже если не прошла (агрессивно)
    native = 2,  // отдать решение NL (по умолчанию)
};

struct lag_record_info
{
    uint32_t  address;        // адрес записи
    int32_t   age_ticks;      // server_tick - record.server_tick
    int32_t   flags;          // record_flags
    float     sim_time;
    float     lagcomp_simtime;
    float     velocity_2d;
    float     duck;
    float     sim_delta;      // расхождение origin/velocity, юнитов
    int32_t   lagcomp_valid;
    const char* reject;       // причина отказа или nullptr
};

struct lag_entity_snapshot
{
    int                index;
    int                count;            // сколько записей в ринге
    int                valid;            // сколько прошло нашу валидацию
    int                chosen;           // индекс выбранной записи в списке (-1 = нет)
    bool               fallback_used;
    lag_record_info    records[16];
};

bool lag_record_init(void* image_base); // резолв таблицы/серверного тика + патчи + поток
void lag_record_shutdown();

bool lag_record_patches_apply(); // preserve valid records + skip break distance

// Применить текущие настройки (патчи + steering) без перезапуска.
void lag_record_apply_settings();
void lag_record_patches_revert();

void lag_record_tick();          // обновить снапшот и выбор (вызывать периодически)

// Снапшот по индексу игрока; nullptr, если данных нет.
const lag_entity_snapshot* lag_record_snapshot(int entity_index);

// Для будущего хука выбора: указатель на запись, которую мы считаем правильной.
// nullptr = нашей записи нет (fallback).
const void* lag_record_chosen_ptr(int entity_index);

// То же в виде адреса (x86): 0 = записи нет.
uint32_t lag_record_chosen(int entity_index);

// Steering: подмена записи внутри выбора NL (пещера на rs-сайте).
// Возвращает false, если сайт не найден/неоднозначен — тогда NL выбирает сам.
bool lag_record_steer_install();
void lag_record_steer_revert();

// Сколько раз пещера подставила нашу запись (для лога).
int  lag_record_steer_hits();

// Диагностика: пишет таблицу по всем игрокам в лог-файл.
void lag_record_dump();

#endif // NEVERLOSE_LAG_RECORD_H
