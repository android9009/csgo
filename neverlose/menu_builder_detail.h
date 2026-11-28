#ifndef FBL_MENU_BUILDER_DETAIL_H
#define FBL_MENU_BUILDER_DETAIL_H

// Чистые (без WinAPI) куски конструктора меню: их удобно тестировать
// на фейковой памяти.

#include <cstdint>
#include <cstring>

namespace fbl
{
    namespace menu
    {
        namespace detail
        {
            // Наши хеши живут в своём диапазоне, чтобы не пересечься с NL.
            constexpr uint32_t kLabelHashBase = 0x4B4C0000;
            constexpr int      kMaxLabels     = 128;
            constexpr int      kMaxLabelLen   = 15;   // SSO: без кучи, без кросс-CRT free

            // NL-овский NLString (16-байтовый SSO + длина + capacity).
            struct nl_string
            {
                union
                {
                    char  buf[16];
                    char* heap;
                };
                uint32_t length;
                uint32_t capacity;
            };

            inline void fill_label_string(nl_string* out, const char* text)
            {
                size_t len = text ? strlen(text) : 0;
                if (len > kMaxLabelLen)
                    len = kMaxLabelLen;

                memset(out->buf, 0, 16);
                if (len)
                    memcpy(out->buf, text, len);

                out->length   = static_cast<uint32_t>(len);
                out->capacity = kMaxLabelLen;
            }

            // Вектор детей в layout'е NL: begin +0x88, end +0x8C, cap +0x90.
            struct node_vector
            {
                uintptr_t begin;
                uintptr_t end;
                uintptr_t cap;
            };

            inline node_vector read_vector(uintptr_t node)
            {
                node_vector v = { 0, 0, 0 };

                if (!node)
                    return v;

                v.begin = *reinterpret_cast<const uint32_t*>(node + 0x88);
                v.end   = *reinterpret_cast<const uint32_t*>(node + 0x8C);
                v.cap   = *reinterpret_cast<const uint32_t*>(node + 0x90);
                return v;
            }

            inline void write_vector(uintptr_t node, node_vector v)
            {
                *reinterpret_cast<uint32_t*>(node + 0x88) = static_cast<uint32_t>(v.begin);
                *reinterpret_cast<uint32_t*>(node + 0x8C) = static_cast<uint32_t>(v.end);
                *reinterpret_cast<uint32_t*>(node + 0x90) = static_cast<uint32_t>(v.cap);
            }

            inline uint32_t vector_count(uintptr_t node)
            {
                node_vector v = read_vector(node);
                if (!v.begin || v.end < v.begin)
                    return 0;

                return static_cast<uint32_t>((v.end - v.begin) / 4);
            }

            inline uintptr_t vector_at(uintptr_t node, uint32_t index)
            {
                node_vector v = read_vector(node);
                if (!v.begin || index >= vector_count(node))
                    return 0;

                return *reinterpret_cast<const uint32_t*>(v.begin + index * 4);
            }

            // Вставка ребёнка с ростом (как в NL: резерв +8).
            // alloc передаётся снаружи, чтобы тесты могли подставить malloc.
            inline bool vector_push(uintptr_t node, uintptr_t child, int pos,
                                    void* (*alloc)(size_t))
            {
                if (!node || !alloc)
                    return false;

                node_vector v = read_vector(node);
                if (!v.begin || v.end < v.begin)
                    return false;

                const uint32_t count = static_cast<uint32_t>((v.end - v.begin) / 4);

                if (pos < 0 || pos > static_cast<int>(count))
                    pos = static_cast<int>(count);

                if (v.end + 4 > v.cap)
                {
                    const uint32_t new_cap = count + 8;
                    auto* buffer = static_cast<uint32_t*>(alloc(new_cap * 4));
                    if (!buffer)
                        return false;

                    memset(buffer, 0, new_cap * 4);

                    if (count)
                        memcpy(buffer, reinterpret_cast<const void*>(v.begin), count * 4);

                    v.begin = reinterpret_cast<uintptr_t>(buffer);
                    v.end   = v.begin + count * 4;
                    v.cap   = v.begin + new_cap * 4;
                    write_vector(node, v);
                }

                for (uint32_t i = count; i > static_cast<uint32_t>(pos); --i)
                {
                    *reinterpret_cast<uint32_t*>(v.begin + i * 4) =
                        *reinterpret_cast<const uint32_t*>(v.begin + (i - 1) * 4);
                }

                *reinterpret_cast<uint32_t*>(v.begin + static_cast<uint32_t>(pos) * 4) =
                    static_cast<uint32_t>(child);

                *reinterpret_cast<uint32_t*>(node + 0x8C) = static_cast<uint32_t>(v.end + 4);
                return true;
            }

            // Два виджета, отличающиеся только значением: ищем байт-значение.
            // 1 -> включённый виджет, 0 -> выключенный. 0 = не смогли определить.
            inline uint32_t pick_value_offset(const uint8_t* on, const uint8_t* off, size_t size)
            {
                if (!on || !off)
                    return 0;

                uint32_t found = 0;
                uint32_t count = 0;
                uint32_t count_rev = 0;

                for (size_t i = 0; i < size; ++i)
                {
                    if (on[i] == 1 && off[i] == 0)
                    {
                        if (!count)
                            found = static_cast<uint32_t>(i);
                        ++count;
                    }
                    else if (on[i] == 0 && off[i] == 1)
                    {
                        ++count_rev;
                    }
                }

                if (count == 1 && count_rev == 0)
                    return found;

                return 0;
            }
        }
    }
}

#endif // FBL_MENU_BUILDER_DETAIL_H
