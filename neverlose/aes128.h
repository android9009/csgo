#ifndef FBL_AES128_H
#define FBL_AES128_H

// ---------------------------------------------------------------------------
//  Минимальный AES-128 (CBC + PKCS#7) — ровно столько, сколько нужно пайплайну
//  NL: сжать LZ4 и зашифровать. Здесь только шифрование.
//
//  Ключ и IV взяты из самого модуля (nl_parser/src/pipeline.rs):
//    key = 64 38 31 56 2A 4B 0F 65 25 59 06 14 70 49 4A 7D
//    iv  = "5aAxpFpna5QqvYMv"
//
//  Проверено на векторе FIPS-197 и на эталоне openssl (см. тесты).
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fbl
{
    namespace aes
    {
        namespace detail
        {
            inline const uint8_t* sbox()
            {
                static const uint8_t table[256] =
                {
                    0x63, 0x7C, 0x77, 0x7B, 0xF2, 0x6B, 0x6F, 0xC5, 0x30, 0x01, 0x67, 0x2B, 0xFE, 0xD7, 0xAB, 0x76,
                    0xCA, 0x82, 0xC9, 0x7D, 0xFA, 0x59, 0x47, 0xF0, 0xAD, 0xD4, 0xA2, 0xAF, 0x9C, 0xA4, 0x72, 0xC0,
                    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC, 0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
                    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A, 0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75,
                    0x09, 0x83, 0x2C, 0x1A, 0x1B, 0x6E, 0x5A, 0xA0, 0x52, 0x3B, 0xD6, 0xB3, 0x29, 0xE3, 0x2F, 0x84,
                    0x53, 0xD1, 0x00, 0xED, 0x20, 0xFC, 0xB1, 0x5B, 0x6A, 0xCB, 0xBE, 0x39, 0x4A, 0x4C, 0x58, 0xCF,
                    0xD0, 0xEF, 0xAA, 0xFB, 0x43, 0x4D, 0x33, 0x85, 0x45, 0xF9, 0x02, 0x7F, 0x50, 0x3C, 0x9F, 0xA8,
                    0x51, 0xA3, 0x40, 0x8F, 0x92, 0x9D, 0x38, 0xF5, 0xBC, 0xB6, 0xDA, 0x21, 0x10, 0xFF, 0xF3, 0xD2,
                    0xCD, 0x0C, 0x13, 0xEC, 0x5F, 0x97, 0x44, 0x17, 0xC4, 0xA7, 0x7E, 0x3D, 0x64, 0x5D, 0x19, 0x73,
                    0x60, 0x81, 0x4F, 0xDC, 0x22, 0x2A, 0x90, 0x88, 0x46, 0xEE, 0xB8, 0x14, 0xDE, 0x5E, 0x0B, 0xDB,
                    0xE0, 0x32, 0x3A, 0x0A, 0x49, 0x06, 0x24, 0x5C, 0xC2, 0xD3, 0xAC, 0x62, 0x91, 0x95, 0xE4, 0x79,
                    0xE7, 0xC8, 0x37, 0x6D, 0x8D, 0xD5, 0x4E, 0xA9, 0x6C, 0x56, 0xF4, 0xEA, 0x65, 0x7A, 0xAE, 0x08,
                    0xBA, 0x78, 0x25, 0x2E, 0x1C, 0xA6, 0xB4, 0xC6, 0xE8, 0xDD, 0x74, 0x1F, 0x4B, 0xBD, 0x8B, 0x8A,
                    0x70, 0x3E, 0xB5, 0x66, 0x48, 0x03, 0xF6, 0x0E, 0x61, 0x35, 0x57, 0xB9, 0x86, 0xC1, 0x1D, 0x9E,
                    0xE1, 0xF8, 0x98, 0x11, 0x69, 0xD9, 0x8E, 0x94, 0x9B, 0x1E, 0x87, 0xE9, 0xCE, 0x55, 0x28, 0xDF,
                    0x8C, 0xA1, 0x89, 0x0D, 0xBF, 0xE6, 0x42, 0x68, 0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16,
                };
                return table;
            }

            inline uint8_t xtime(uint8_t x)
            {
                return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1B : 0x00));
            }

            inline void expand_key(const uint8_t key[16], uint8_t round_keys[176])
            {
                static const uint8_t rcon[10] =
                    { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36 };

                memcpy(round_keys, key, 16);

                for (int i = 16; i < 176; i += 4)
                {
                    uint8_t temp[4];
                    memcpy(temp, round_keys + i - 4, 4);

                    if (i % 16 == 0)
                    {
                        const uint8_t t0 = temp[0];
                        temp[0] = static_cast<uint8_t>(sbox()[temp[1]] ^ rcon[i / 16 - 1]);
                        temp[1] = sbox()[temp[2]];
                        temp[2] = sbox()[temp[3]];
                        temp[3] = sbox()[t0];
                    }

                    for (int j = 0; j < 4; ++j)
                        round_keys[i + j] = static_cast<uint8_t>(round_keys[i - 16 + j] ^ temp[j]);
                }
            }
        }

        inline void encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16])
        {
            uint8_t keys[176];
            detail::expand_key(key, keys);

            uint8_t state[16];
            memcpy(state, in, 16);

            for (int i = 0; i < 16; ++i)
                state[i] ^= keys[i];

            for (int round = 1; round <= 10; ++round)
            {
                for (int i = 0; i < 16; ++i)
                    state[i] = detail::sbox()[state[i]];

                // ShiftRows (column-major layout: state[c*4 + r])
                uint8_t tmp[16];
                for (int c = 0; c < 4; ++c)
                    for (int r = 0; r < 4; ++r)
                        tmp[c * 4 + r] = state[((c + r) % 4) * 4 + r];
                memcpy(state, tmp, 16);

                if (round != 10)
                {
                    for (int c = 0; c < 4; ++c)
                    {
                        uint8_t* col = state + c * 4;
                        const uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                        const uint8_t all = static_cast<uint8_t>(a0 ^ a1 ^ a2 ^ a3);
                        col[0] = static_cast<uint8_t>(a0 ^ all ^ detail::xtime(static_cast<uint8_t>(a0 ^ a1)));
                        col[1] = static_cast<uint8_t>(a1 ^ all ^ detail::xtime(static_cast<uint8_t>(a1 ^ a2)));
                        col[2] = static_cast<uint8_t>(a2 ^ all ^ detail::xtime(static_cast<uint8_t>(a2 ^ a3)));
                        col[3] = static_cast<uint8_t>(a3 ^ all ^ detail::xtime(static_cast<uint8_t>(a3 ^ a0)));
                    }
                }

                for (int i = 0; i < 16; ++i)
                    state[i] ^= keys[round * 16 + i];
            }

            memcpy(out, state, 16);
        }

        // CBC + PKCS#7. Возвращает длину шифротекста (кратна 16).
        inline size_t cbc_encrypt(const uint8_t key[16], const uint8_t iv[16],
                                  const uint8_t* data, size_t size, uint8_t* out)
        {
            const size_t pad = 16 - (size % 16);
            const size_t total = size + pad;

            uint8_t prev[16];
            memcpy(prev, iv, 16);

            uint8_t block[16];

            for (size_t offset = 0; offset < total; offset += 16)
            {
                for (size_t i = 0; i < 16; ++i)
                {
                    const size_t at = offset + i;
                    const uint8_t byte = (at < size) ? data[at] : static_cast<uint8_t>(pad);
                    block[i] = static_cast<uint8_t>(byte ^ prev[i]);
                }

                encrypt_block(key, block, out + offset);
                memcpy(prev, out + offset, 16);
            }

            return total;
        }
    }
}

#endif // FBL_AES128_H
