#ifndef SHA256
#define SHA256

#include <cstdio>
#include <cstdint>
#include <cstring>
// #include <immintrin.h>

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define CH(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define EP0(x) (ROTR(x, 2) ^ ROTR(x, 13) ^ ROTR(x, 22))
#define EP1(x) (ROTR(x, 6) ^ ROTR(x, 11) ^ ROTR(x, 25))
#define SIG0(x) (ROTR(x, 7) ^ ROTR(x, 18) ^ ((x) >> 3))
#define SIG1(x) (ROTR(x, 17) ^ ROTR(x, 19) ^ ((x) >> 10))

static const uint32_t K[64] = 
{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

/**
 * @brief sha256 standard function
 * @param input BE
 * @param len data length, max 512 bytes
 * @param output BE
 */
inline void sha256(const uint8_t* input, size_t len, uint8_t* output)
{
    uint32_t h[8] = 
    {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };

    //Prepare buffer with padding
    uint8_t msg[576] = {0}; //adding a block len + 64
    memcpy(msg, input, len);
    uint64_t bit_len = (uint64_t)len * 8;
    msg[len] = 0x80;
    size_t padded_len = len + 1 + 8;
    size_t size = (padded_len + 63) & ~63;
    for(int i = 0; i < 8; ++i) msg[size - i - 1] = (uint8_t)(bit_len >> (i * 8));

    //512 bit blocks
    for(size_t i = 0; i < size; i += 64) 
    {
        uint32_t w[64];
        for(int j = 0; j < 16; j++) 
        {
            const uint8_t* p = &msg[i + j * 4];
            w[j] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | 
                   ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
        }
        for (int j = 16; j < 64; j++) 
            w[j] = SIG1(w[j - 2]) + w[j - 7] + SIG0(w[j - 15]) + w[j - 16];
        
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], n = h[7];

        for(int j = 0; j < 64; j++) 
        {
            uint32_t t1 = n + EP1(e) + CH(e, f, g) + K[j] + w[j];
            uint32_t t2 = EP0(a) + MAJ(a, b, c);
            n = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }

        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += n;
    }

    for(int i = 0; i < 8; i++) //BE
    {
        output[i*4]   = (h[i] >> 24) & 0xFF;
        output[i*4+1] = (h[i] >> 16) & 0xFF;
        output[i*4+2] = (h[i] >> 8) & 0xFF;
        output[i*4+3] = h[i] & 0xFF;
    }
}

/**
 * @brief Double sha256 function
 * @param input BE
 * @param len data length, max 512 bytes
 * @param output BE
 */
inline void double_sha256(const uint8_t* input, size_t len, uint8_t* output) 
{
    uint8_t first_hash[32];
    sha256(input, len, first_hash);  //First pass, result is always 32 bytes
    sha256(first_hash, 32, output);  //Second pass
}

/**
 * @brief sha256 to calculate midstate, saves internal registers
 * @param input data in LE
 * @param output data output 32 bytes in LE
 */
inline void sha256_midstate(const uint32_t* input, uint32_t* output) 
{
    //standard const data
    uint32_t h[8] = 
    {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };

    uint32_t w[64];

    //Prepare w for first block
    for (int j = 0; j < 16; j++) 
        w[j] = __builtin_bswap32(input[j]); 

    for (int j = 16; j < 64; ++j) 
        w[j] = SIG1(w[j - 2]) + w[j - 7] + SIG0(w[j - 15]) + w[j - 16];

    //Transform
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], n = h[7];

    for (int j = 0; j < 64; ++j) 
    {
        uint32_t t1 = n + EP1(e) + CH(e, f, g) + K[j] + w[j];
        uint32_t t2 = EP0(a) + MAJ(a, b, c);
        n = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    output[0] = h[0] + a;
    output[1] = h[1] + b;
    output[2] = h[2] + c;
    output[3] = h[3] + d;
    output[4] = h[4] + e;
    output[5] = h[5] + f;
    output[6] = h[6] + g;
    output[7] = h[7] + n;
}

#define SHA256_STEP(a, b, c, d, e, f, g, h, k, w) { \
    uint32_t t1 = h + EP1(e) + CH(e, f, g) + k + w; \
    uint32_t t2 = EP0(a) + MAJ(a, b, c); \
    d += t1; \
    h = t1 + t2; \
}

#define EXPAND_W(w_curr, w_minus15, w_minus7, w_minus2) \
    w_curr = SIG1(w_minus2) + w_minus7 + SIG0(w_minus15) + w_curr;

#define ROUND_BLOCK_16(k_idx) \
    EXPAND_W(w0,  w1,  w9,  w14); SHA256_STEP(a, b, c, d, e, f, g, h, K[k_idx + 0],  w0);  \
    EXPAND_W(w1,  w2,  w10, w15); SHA256_STEP(h, a, b, c, d, e, f, g, K[k_idx + 1],  w1);  \
    EXPAND_W(w2,  w3,  w11, w0);  SHA256_STEP(g, h, a, b, c, d, e, f, K[k_idx + 2],  w2);  \
    EXPAND_W(w3,  w4,  w12, w1);  SHA256_STEP(f, g, h, a, b, c, d, e, K[k_idx + 3],  w3);  \
    EXPAND_W(w4,  w5,  w13, w2);  SHA256_STEP(e, f, g, h, a, b, c, d, K[k_idx + 4],  w4);  \
    EXPAND_W(w5,  w6,  w14, w3);  SHA256_STEP(d, e, f, g, h, a, b, c, K[k_idx + 5],  w5);  \
    EXPAND_W(w6,  w7,  w15, w4);  SHA256_STEP(c, d, e, f, g, h, a, b, K[k_idx + 6],  w6);  \
    EXPAND_W(w7,  w8,  w0,  w5);  SHA256_STEP(b, c, d, e, f, g, h, a, K[k_idx + 7],  w7);  \
    EXPAND_W(w8,  w9,  w1,  w6);  SHA256_STEP(a, b, c, d, e, f, g, h, K[k_idx + 8],  w8);  \
    EXPAND_W(w9,  w10, w2,  w7);  SHA256_STEP(h, a, b, c, d, e, f, g, K[k_idx + 9],  w9);  \
    EXPAND_W(w10, w11, w3,  w8);  SHA256_STEP(g, h, a, b, c, d, e, f, K[k_idx + 10], w10); \
    EXPAND_W(w11, w12, w4,  w9);  SHA256_STEP(f, g, h, a, b, c, d, e, K[k_idx + 11], w11); \
    EXPAND_W(w12, w13, w5,  w10); SHA256_STEP(e, f, g, h, a, b, c, d, K[k_idx + 12], w12); \
    EXPAND_W(w13, w14, w6,  w11); SHA256_STEP(d, e, f, g, h, a, b, c, K[k_idx + 13], w13); \
    EXPAND_W(w14, w15, w7,  w12); SHA256_STEP(c, d, e, f, g, h, a, b, K[k_idx + 14], w14); \
    EXPAND_W(w15, w0,  w8,  w13); SHA256_STEP(b, c, d, e, f, g, h, a, K[k_idx + 15], w15); 

//optimized, reduced ticks per round
inline void sha256_transform_fast(uint32_t* h_state, uint32_t* w_in) 
{
    uint32_t a = h_state[0], b = h_state[1], c = h_state[2], d = h_state[3];
    uint32_t e = h_state[4], f = h_state[5], g = h_state[6], h = h_state[7];

    uint32_t w0 = w_in[0],  w1 = w_in[1],  w2 = w_in[2],  w3 = w_in[3];
    uint32_t w4 = w_in[4],  w5 = w_in[5],  w6 = w_in[6],  w7 = w_in[7];
    uint32_t w8 = w_in[8],  w9 = w_in[9],  w10 = w_in[10], w11 = w_in[11];
    uint32_t w12 = w_in[12], w13 = w_in[13], w14 = w_in[14], w15 = w_in[15];

    //Rounds 0-7
    SHA256_STEP(a, b, c, d, e, f, g, h, K[0], w0);
    SHA256_STEP(h, a, b, c, d, e, f, g, K[1], w1);
    SHA256_STEP(g, h, a, b, c, d, e, f, K[2], w2);
    SHA256_STEP(f, g, h, a, b, c, d, e, K[3], w3);
    SHA256_STEP(e, f, g, h, a, b, c, d, K[4], w4);
    SHA256_STEP(d, e, f, g, h, a, b, c, K[5], w5);
    SHA256_STEP(c, d, e, f, g, h, a, b, K[6], w6);
    SHA256_STEP(b, c, d, e, f, g, h, a, K[7], w7);

    //Rounds 8-15
    SHA256_STEP(a, b, c, d, e, f, g, h, K[8], w8);
    SHA256_STEP(h, a, b, c, d, e, f, g, K[9], w9);
    SHA256_STEP(g, h, a, b, c, d, e, f, K[10], w10);
    SHA256_STEP(f, g, h, a, b, c, d, e, K[11], w11);
    SHA256_STEP(e, f, g, h, a, b, c, d, K[12], w12);
    SHA256_STEP(d, e, f, g, h, a, b, c, K[13], w13);
    SHA256_STEP(c, d, e, f, g, h, a, b, K[14], w14);
    SHA256_STEP(b, c, d, e, f, g, h, a, K[15], w15);

    //other rounds
    ROUND_BLOCK_16(16);
    ROUND_BLOCK_16(32);
    ROUND_BLOCK_16(48);

    h_state[0] += a; h_state[1] += b; h_state[2] += c; h_state[3] += d;
    h_state[4] += e; h_state[5] += f; h_state[6] += g; h_state[7] += h;
}

#endif /*SHA256*/