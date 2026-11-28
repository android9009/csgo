#ifndef FBL_NATIVE_BT_DETAIL_H
#define FBL_NATIVE_BT_DETAIL_H

// Чистые разборщики кода для патчей нативного бэктрека: без WinAPI, без
// состояния — их можно гонять тестами на хосте.
//
// Идея (взята из присланного патча, но реализована по-своему): не хардкодить
// опкоды возврата, а брать их из самой функции. Тогда наш early-return не
// разъедется со стеком вызывающего, даже если функция — stdcall с чисткой
// аргументов (`ret imm16`).

#include <cstddef>
#include <cstdint>

namespace fbl
{
    namespace bt
    {
        namespace detail
        {
            // Хвост функции: последний значимый байт после паддинга (CC/90).
            //   0 -> ret не найден (хвост обрезан, tail-call, jmp-таблица),
            //   1 -> C3 (cdecl/thiscall/fastcall),
            //   3 -> C2 imm16 (stdcall).
            // out заполняется самими байтами возврата — их и подставляем в payload.
            inline int detect_ret(const uint8_t* fn, size_t size, uint8_t out[3])
            {
                if (!fn || size < 3)
                    return 0;

                int i = static_cast<int>(size) - 1;

                while (i > 0 && (fn[i] == 0xCC || fn[i] == 0x90))
                    --i;

                if (i >= 2 && fn[i - 2] == 0xC2)
                {
                    out[0] = 0xC2;
                    out[1] = fn[i - 1];
                    out[2] = fn[i];
                    return 3;
                }

                if (fn[i] == 0xC3)
                {
                    out[0] = 0xC3;
                    return 1;
                }

                return 0;
            }

            struct imm_match
            {
                uint32_t offset;   // от начала функции
                int      len;      // 1 или 4
            };

            // Где в функции лежит это значение в формах, длину которых можно
            // переписать не задев соседние инструкции.
            // Возвращает число найденных (может превышать max — вызывающий
            // именно так и определяет неоднозначность).
            inline int find_immediates(const uint8_t* fn, size_t size, uint32_t value,
                                       imm_match* out, int max)
            {
                if (!fn || size < 2)
                    return 0;

                const uint8_t imm8 = static_cast<uint8_t>(value & 0xFF);
                int found = 0;

                for (size_t i = 0; i + 1 < size; ++i)
                {
                    if (fn[i] == 0x6A && fn[i + 1] == imm8)                  // push imm8
                    {
                        if (out && found < max)
                            out[found] = { static_cast<uint32_t>(i + 1), 1 };
                        ++found;
                    }
                    else if (fn[i] == 0x83 && i + 2 < size &&                // grp1 r/m32, imm16
                             (fn[i + 1] >> 6) == 3 && fn[i + 2] == imm8)
                    {
                        if (out && found < max)
                            out[found] = { static_cast<uint32_t>(i + 2), 1 };
                        ++found;
                    }
                    else if (fn[i] >= 0xB8 && fn[i] <= 0xBF && i + 4 < size) // mov r32, imm32
                    {
                        const uint32_t encoded = static_cast<uint32_t>(fn[i + 1]) |
                                                 (static_cast<uint32_t>(fn[i + 2]) << 8) |
                                                 (static_cast<uint32_t>(fn[i + 3]) << 16) |
                                                 (static_cast<uint32_t>(fn[i + 4]) << 24);

                        if (encoded == value)
                        {
                            if (out && found < max)
                                out[found] = { static_cast<uint32_t>(i + 1), 4 };
                            ++found;
                        }
                    }
                }

                return found;
            }

            inline void encode_imm(uint32_t value, int len, uint8_t out[4])
            {
                out[0] = static_cast<uint8_t>(value & 0xFF);

                if (len >= 4)
                {
                    out[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
                    out[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
                    out[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
                }
            }

            // Хвост функции похож на настоящий: ret + паддинг после него.
            // Нужен для проверки, что база модуля привязана верно: если сдвиг
            // не тот, «функции» рассыпаются и проверка не набирает порог.
            inline bool looks_like_function(const uint8_t* fn, size_t size)
            {
                uint8_t ret[3] = { 0 };
                const int len = detect_ret(fn, size, ret);

                if (len == 0)
                    return false;

                const int ret_end = static_cast<int>(size) - 1;
                for (int i = ret_end; i > ret_end - 6 && i >= 0; --i)
                {
                    if (fn[i] != 0xCC && fn[i] != 0x90)
                        break;
                }

                return true;
            }
        }
    }
}

#endif // FBL_NATIVE_BT_DETAIL_H
