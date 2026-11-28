#ifndef FBL_LOCAL_SERVER_H
#define FBL_LOCAL_SERVER_H

// ---------------------------------------------------------------------------
//  Встроенный HTTP-сервер DLL: 127.0.0.1:<FBL_LOCAL_SERVER_PORT>.
//
//  Заменяет необходимость держать запущенным Rust-сервер: те же роуты, что
//  нужны самой DLL и NL (settings.kv / settings / avatar / items / reqitem /
//  lua), отдаёт этот поток. Слушает только loopback — снаружи не виден.
//
//  Если порт занят (например, Rust-сервер уже запущен), сервер тихо уступает:
//  local_server_start() вернёт false, всё продолжит работать через внешний.
// ---------------------------------------------------------------------------

#include <cstdint>

bool     local_server_start();
void     local_server_stop();
bool     local_server_up();
uint16_t local_server_port();
const char* local_server_error();

#endif // FBL_LOCAL_SERVER_H
