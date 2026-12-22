// kernel.cl
#pragma OPENCL EXTENSION cl_amd_media_ops : enable

//AMD GCN Optimization
#define ROR(x, n) rotate(x, 32u - (uint)n)
#define Ch(x, y, z)  bitselect(z, y, x)
#define Maj(x, y, z) bitselect(x, y, (z ^ x))

#define SB0(x) (rotate(x, 30u) ^ rotate(x, 19u) ^ rotate(x, 10u))
#define SB1(x) (rotate(x, 26u) ^ rotate(x, 21u) ^ rotate(x, 7u))
#define SS0(x) (rotate(x, 25u) ^ rotate(x, 14u) ^ (x >> 3u))
#define SS1(x) (rotate(x, 15u) ^ rotate(x, 13u) ^ (x >> 10u))

__constant uint K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

inline void sha256_transform(uint* h, uint* w) 
{
    uint a = h[0], b = h[1], c = h[2], d = h[3];
    uint e = h[4], f = h[5], g = h[6], hv = h[7];

    //First 16 rounds
    #pragma unroll(16)
    for (int i = 0; i < 16; i++) 
    {
        uint t1 = hv + SB1(e) + Ch(e, f, g) + K[i] + w[i];
        uint t2 = SB0(a) + Maj(a, b, c);
        hv = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    //Next 48 rounds, expand inside
    #pragma unroll(4)
    for (int i = 16; i < 64; i++) 
    {
        //expand w
        uint s0 = SS0(w[(i - 15) & 15]);
        uint s1 = SS1(w[(i - 2) & 15]);
        w[i & 15] = s1 + w[(i - 7) & 15] + s0 + w[i & 15];

        uint t1 = hv + SB1(e) + Ch(e, f, g) + K[i] + w[i & 15];
        uint t2 = SB0(a) + Maj(a, b, c);
        hv = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    //update state
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hv;
}


#define SHA256_STEP(a, b, c, d, e, f, g, h, k, w) { \
    uint t1 = h + SB1(e) + Ch(e, f, g) + k + w; \
    uint t2 = SB0(a) + Maj(a, b, c); \
    d += t1; \
    h = t1 + t2; \
}

#define EXPAND_W(w_curr, w_minus15, w_minus7, w_minus2) \
    w_curr = SS1(w_minus2) + w_minus7 + SS0(w_minus15) + w_curr;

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
inline void sha256_transform_fast(uint* h_state, uint* w_in) 
{
    uint a = h_state[0], b = h_state[1], c = h_state[2], d = h_state[3];
    uint e = h_state[4], f = h_state[5], g = h_state[6], h = h_state[7];

    uint w0 = w_in[0],  w1 = w_in[1],  w2 = w_in[2],  w3 = w_in[3];
    uint w4 = w_in[4],  w5 = w_in[5],  w6 = w_in[6],  w7 = w_in[7];
    uint w8 = w_in[8],  w9 = w_in[9],  w10 = w_in[10], w11 = w_in[11];
    uint w12 = w_in[12], w13 = w_in[13], w14 = w_in[14], w15 = w_in[15];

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

__kernel void SHA256_GPU(
    __constant uint* midstate, //8 uint from CPU
    __constant uint* tail,     //leftover data (ntime, nbits)
    __constant uint* share_target,   //difficulty (last 4-8 bytes for comparison)
    __global uint* output_nonces,   //output nonce
    __global uint* nonce_count,
    const uint max_nonce,
    const uint total_nonce)        //total nonce
{
    uint gid = get_global_id(0) + total_nonce; //current nonce in LE
    uint h1[8]; //no need to init with 0
    uint w[16] = {0};

    //---- First Round ----
    
    uint nonce_be = as_uint(as_uchar4(gid).wzyx);   //convert to BE
    #pragma unroll(8)                               //Prepare state from Midstate
    for(int i = 0; i < 8; ++i) h1[i] = midstate[i];

    //Prepare array W for second block of first hash 64 bytes
    //holds ntime, nbits, nonce + padding SHA-256, all data in BE
    w[0] = tail[0];     //merkle root (in BE from CPU)
    w[1] = tail[1];     //ntime (in BE from CPU)
    w[2] = tail[2];     //nbits (in BE from CPU)
    w[3] = nonce_be;    //nonce in BE
    w[4] = 0x80000000;  //stop byte SHA-256
    w[15] = 0x00000280; //80 bytes * 8 = 640 bits (0x280)
    sha256_transform_fast(h1, w);
    for(int i = 0; i < 16; ++i) w[i] = 0;
    
    //---- Second Round ----

    //SHA256 const
    uint h2[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 
                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    //Prepare array w for second hash (32 bytes + padding)   
    //copy first round result to w
    #pragma unroll(8)
    for(int i = 0; i < 8; i++) w[i] = h1[i];
    w[8] = 0x80000000; //stop byte after 32 bytes data
    w[15] = 0x00000100;    //data length 32 bytes * 8 = 256 bits
    sha256_transform_fast(h2, w);

    //---- Check result ----

    bool fs = false;    //found_share
    //A = 0x12345678; in memory 78 56 34 12
    //B = 0x12345679; in memory 79 56 34 12
    //Where 12 is MSB and 79 is LSB
    //Logic: if MSB A < MSB B => A < B in descend order
    
    //check share
    //h2 - BE!!!!!!!!!!!!!!!!!!!!! 

    for(int i = 0; i < 8; i++) 
        h2[i] = as_uint(as_uchar4(h2[i]).wzyx);

    for(int i = 7; i >= 0; --i) 
    {
        if(h2[i] < share_target[i]) { fs = true; break; }
        if(h2[i] > share_target[i]) break;
        if(i == 0) fs = true; 
    }

    if(fs)
    {
        uint index = atomic_inc(nonce_count);
        if(index < max_nonce) output_nonces[index] = gid;
    }
}