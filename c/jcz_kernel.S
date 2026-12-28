.intel_syntax noprefix
.text
.globl jcz_full_update
.type jcz_full_update, @function
.p2align 4

// bool jcz_full_update(const Tables *rdi, JczState *rsi)
//
// Tables offsets (rdi):
//   0x0200: jcz_closed_forced[512] (u64)
//   0x1200: jcz_neigh_col[512]     (u64)
//   0x2200: jcz_expand[512]        (u32)
//   0x2a00: jcz_same_band_ok[32]   (u32)
//   0x2a80: jcz_neigh_pair[32]     (u16)
//
// JczState offsets (rsi):
//   0x00: poss[32]     (u32)
//   0x80: dirty        (u32)
//   0x84: unsolved[4]  (u32)
//   0x94: pairs[4]     (u32)
//
// Persistent register allocation inside jcz_full_update:
//   rdi  = Tables *t
//   rsi  = JczState *st
//   r12d = 0x01249249 (BMI2 pext mask for 9x3-bit minirow shrink)
//   r10d = current batch bitmask (in update_all)
//   r9d  = next pending bitmask  (in update_all)
//   ymm0 = 0 (zero vector for AVX2 comparisons)

jcz_full_update:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15

    mov     r9d, dword ptr [rsi + 0x80]
    mov     dword ptr [rsi + 0x80], 0
    mov     r12d, 0x01249249
    vpxor   ymm0, ymm0, ymm0

.Louter_loop:
    // ---------------- jcz_update_all(pending = r9d) ----------------
.Lbatch_loop:
    mov     r10d, r9d
    test    r10d, r10d
    jz      .Lcheck_solved
    xor     r9d, r9d

.p2align 4
.Lsb_loop:
    tzcnt   r11d, r10d                  // sb = ctz(batch)
    blsr    r10d, r10d                  // batch &= batch - 1
    btr     r9d, r11d                   // pending &= ~(1 << sb)

    mov     ebx, dword ptr [rsi + r11*4] // m0 = st->poss[sb]

#if defined(__BMI2__) && !defined(__znver1__) && !defined(__znver2__)
    // Zero-load BMI2 pext minirow shrink (3-cycle hardware pext on Intel Haswell+ / AMD Zen 3+):
    // s = pext(m0 | (m0 >> 1) | (m0 >> 2), 0x01249249)
    mov     edx, ebx
    shr     edx, 1
    mov     eax, ebx
    shr     eax, 2
    or      edx, ebx
    or      edx, eax
    pext    edx, edx, r12d              // edx = s (0..511), 0 memory loads!
#else
    // 3-LUT minirow shrink (avoids microcoded ~18-cycle pext on AMD Zen 1/2):
    mov     edx, ebx
    and     edx, 0x1ff
    movzx   edx, byte ptr [rdi + rdx]
    mov     eax, ebx
    shr     eax, 9
    and     eax, 0x1ff
    movzx   eax, byte ptr [rdi + rax]
    shl     eax, 3
    or      edx, eax
    mov     eax, ebx
    shr     eax, 18
    and     eax, 0x1ff
    movzx   eax, byte ptr [rdi + rax]
    shl     eax, 6
    or      edx, eax
#endif

    mov     r14, qword ptr [rdi + rdx*8 + 0x0200] // cf = jcz_closed_forced[s]
    test    r14d, r14d
    jz      .Lret_false
    and     ebx, r14d                   // m = m0 & allowed

    // cols = (m | (m >> 9) | (m >> 18)) & 0x1ff
    mov     eax, ebx
    shr     eax, 9
    mov     edx, ebx
    shr     edx, 18
    or      eax, ebx
    or      eax, edx
    and     eax, 0x1ff
    mov     r15, qword ptr [rdi + rax*8 + 0x1200] // nc = jcz_neigh_col[cols]

    // Neighbor subbands n1, n2
    movzx   eax, word ptr [rdi + r11*2 + 0x2a80]
    mov     edx, eax
    and     edx, 31                     // n1
    shr     eax, 8                      // n2 (0..26)

    // Branchless neighbor updates (no mispredicts!)
    mov     r8d, dword ptr [rsi + rdx*4]
    mov     ecx, r8d
    and     ecx, r15d
    mov     dword ptr [rsi + rdx*4], ecx
    mov     ebp, 1
    shlx    edx, ebp, edx
    xor     r13d, r13d
    cmp     ecx, r8d
    cmove   edx, r13d
    or      r9d, edx

    mov     r8d, dword ptr [rsi + rax*4]
    mov     ecx, r8d
    and     ecx, r15d
    mov     dword ptr [rsi + rax*4], ecx
    shlx    eax, ebp, eax
    cmp     ecx, r8d
    cmove   eax, r13d
    or      r9d, eax

    // solved_mr = ((cf & nc) >> 32) & 511
    and     r14, r15
    shr     r14, 32
    and     r14d, 511
    jz      .Lstore_m_next

    // Slow path: at least one cell solved in this subband -> AVX2 band sweep
    mov     edx, dword ptr [rdi + r14*4 + 0x2200] // jcz_expand[solved_mr]
    and     edx, ebx                    // solved = expand & m
    mov     ecx, edx
    not     ecx                         // keep = ~solved

    // band = (sb >= 9) + (sb >= 18), base = band * 9
    xor     eax, eax
    xor     r8d, r8d
    cmp     r11d, 9
    setae   al
    cmp     r11d, 18
    setae   r8b
    add     eax, r8d                    // eax = band (0..2)
    and     dword ptr [rsi + rax*4 + 0x84], ecx // st->unsolved[band] &= keep

    lea     r8d, [rax + rax*8]          // r8d = base = band * 9
    vmovd   xmm2, edx
    vpbroadcastd ymm2, xmm2             // ymm2 = splat(solved)
    vmovdqu ymm1, ymmword ptr [rsi + r8*4]
    vpandn  ymm3, ymm2, ymm1            // nv = v & ~solved
    vmovdqu ymmword ptr [rsi + r8*4], ymm3
    vpcmpeqd ymm1, ymm3, ymm1
    vmovmskps eax, ymm1
    xor     eax, 0xff                   // m8 = bitmask(nv != v)

    mov     r13d, dword ptr [rsi + r8*4 + 32]
    andn    ecx, edx, r13d              // nv8 = v8 & ~solved
    cmp     ecx, r13d
    je      .Lno_lane8
    mov     dword ptr [rsi + r8*4 + 32], ecx
    or      eax, 256
.Lno_lane8:

    shlx    eax, eax, r8d               // sw << base
    btr     eax, r11d                   // & ~(1 << sb)
    or      r9d, eax

.Lstore_m_next:
    mov     dword ptr [rsi + r11*4], ebx // st->poss[sb] = m
    test    r10d, r10d
    jnz     .Lsb_loop
    jmp     .Lbatch_loop

    // ---------------- jcz_is_solved ----------------
.Lcheck_solved:
    mov     eax, dword ptr [rsi + 0x84]
    or      eax, dword ptr [rsi + 0x88]
    or      eax, dword ptr [rsi + 0x8c]
    jz      .Lret_true

    // ---------------- jcz_naked_singles (Wallace CSA) ----------------
    xor     r9d, r9d                    // new_dirty = 0
    xor     r13d, r13d                  // band = 0
    xor     r14d, r14d                  // base = 0 (0, 9, 18)

.p2align 4
.Lband_loop:
    mov     r15d, dword ptr [rsi + r13*4 + 0x84] // un = st->unsolved[band]
    test    r15d, r15d
    jnz     .Lband_active
    mov     dword ptr [rsi + r13*4 + 0x94], 0    // st->pairs[band] = 0
    jmp     .Lband_next

.Lband_active:
    // Full adder 0: poss[base + 0, 1, 2] -> s0 (eax), k0 (edx)
    mov     eax, dword ptr [rsi + r14*4 + 0]
    mov     ecx, dword ptr [rsi + r14*4 + 4]
    mov     edx, eax
    and     edx, ecx                    // a0 & b0
    xor     eax, ecx                    // x0 = a0 ^ b0
    mov     ecx, dword ptr [rsi + r14*4 + 8]
    mov     r8d, eax
    and     r8d, ecx                    // c0 & x0
    or      edx, r8d                    // k0
    xor     eax, ecx                    // s0

    // Full adder 1: poss[base + 3, 4, 5] -> s1 (ebx), k1 (ebp)
    mov     ebx, dword ptr [rsi + r14*4 + 12]
    mov     ecx, dword ptr [rsi + r14*4 + 16]
    mov     ebp, ebx
    and     ebp, ecx
    xor     ebx, ecx
    mov     ecx, dword ptr [rsi + r14*4 + 20]
    mov     r8d, ebx
    and     r8d, ecx
    or      ebp, r8d                    // k1
    xor     ebx, ecx                    // s1

    // Full adder 2: poss[base + 6, 7, 8] -> s2 (r10d), k2 (r11d)
    mov     r10d, dword ptr [rsi + r14*4 + 24]
    mov     ecx, dword ptr [rsi + r14*4 + 28]
    mov     r11d, r10d
    and     r11d, ecx
    xor     r10d, ecx
    mov     ecx, dword ptr [rsi + r14*4 + 32]
    mov     r8d, r10d
    and     r8d, ecx
    or      r11d, r8d                   // k2
    xor     r10d, ecx                   // s2

    // Combine s0 (eax), s1 (ebx), s2 (r10d) -> sum_lo (ecx), c_lo (r8d)
    mov     ecx, eax
    and     eax, ebx                    // s0 & s1
    xor     ecx, ebx                    // xs = s0 ^ s1
    mov     r8d, ecx
    and     r8d, r10d                   // s2 & xs
    or      r8d, eax                    // c_lo
    xor     ecx, r10d                   // sum_lo

    // ge2 = (k0 | k1) | (k2 | c_lo)
    // Live: edx=k0, ebp=k1, r11d=k2, r8d=c_lo, ecx=sum_lo
    mov     eax, edx
    or      eax, ebp                    // k01 = k0 | k1
    mov     ebx, r11d
    or      ebx, r8d                    // k23 = k2 | c_lo
    and     r11d, r8d                   // k2 & c_lo
    mov     r10d, eax
    or      r10d, ebx                   // ge2 = k01 | k23

    // Check (sum_lo | ge2) == 0x07ffffff
    mov     r8d, ecx
    or      r8d, r10d
    cmp     r8d, 0x07ffffff
    jne     .Lret_false

    // ge4 = (k0 & k1) | (k2 & c_lo) | (k01 & k23)
    and     edx, ebp                    // k0 & k1
    and     eax, ebx                    // k01 & k23
    or      edx, r11d
    or      edx, eax                    // ge4

    // pairs = (~sum_lo) & (ge2 ^ ge4)
    xor     edx, r10d                   // ge2 ^ ge4
    andn    edx, ecx, edx               // (~sum_lo) & (ge2 ^ ge4)
    mov     dword ptr [rsi + r13*4 + 0x94], edx

    // singles = (~ge2) & un
    andn    ebx, r10d, r15d
    test    ebx, ebx
    jz      .Lband_next

    // AVX2 single-digit extraction loop for this band
    vmovdqu ymm1, ymmword ptr [rsi + r14*4]
.Lsingle_loop:
    tzcnt   eax, ebx                    // pos
    blsr    ebx, ebx                    // singles &= singles - 1
    mov     edx, 1
    shlx    edx, edx, eax               // bit = 1 << pos
    vmovd   xmm2, edx
    vpbroadcastd ymm2, xmm2
    vpand   ymm2, ymm2, ymm1
    vpcmpeqd ymm2, ymm2, ymm0
    vmovmskps ecx, ymm2
    xor     ecx, 0xff
    or      ecx, 256
    tzcnt   ecx, ecx                    // d (0..8)
    add     ecx, r14d                   // sb = base + d
    mov     r8d, dword ptr [rsi + rcx*4]
    test    r8d, edx
    jz      .Lret_false
    and     r8d, dword ptr [rdi + rax*4 + 0x2a00] // jcz_same_band_ok[pos]
    mov     dword ptr [rsi + rcx*4], r8d
    bts     r9d, ecx                    // new_dirty |= (1 << sb)
    test    ebx, ebx
    jnz     .Lsingle_loop

.Lband_next:
    add     r14d, 9
    inc     r13d
    cmp     r13d, 3
    jb      .Lband_loop

    test    r9d, r9d
    jnz     .Louter_loop

.Lret_true:
    vzeroupper
    mov     eax, 1
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret

.Lret_false:
    vzeroupper
    xor     eax, eax
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
.size jcz_full_update, .-jcz_full_update
