#!/bin/bash
# QEMU with VexRiscv's fused multiply-add: sim/build/qemu-riscv32-vex (runs inside gamecore-stage2).
# VexRiscv keeps 24 fraction bits of the product plus one bit that is set if anything was cut
# off (FpuCore.scala, "FMA Precision lost"), and its adder keeps no guard bit of what it shifts
# out. Real QEMU rounds only once, after the exact sum, as IEEE 754 asks.
set -e
ln -sfn /opt/qemu-src /tmp/qemu-10.1.2; cd /tmp/qemu-10.1.2
python3 -I - <<'PY'
p = 'target/riscv/fpu_helper.c'
s = open(p).read()
a = '''    return nanbox_s(env, float32_muladd(frs1, frs2, frs3, flags,
                                        &env->fp_status));'''
assert s.count(a) == 1
s = s.replace(a, '''    float_status *st = &env->fp_status;
    if (!float32_is_any_nan(frs1) && !float32_is_any_nan(frs2) && !float32_is_any_nan(frs3)
        && !float32_is_infinity(frs1) && !float32_is_infinity(frs2) && !float32_is_infinity(frs3)
        && !float32_is_zero(frs1) && !float32_is_zero(frs2)) {
        /* The product of two floats is exact in a double. */
        uint64_t p = float64_val(float64_mul(float32_to_float64(frs1, st), float32_to_float64(frs2, st), st));
        uint64_t cut = (1ull << 28) - 1;
        if (p & cut) {
            p = (p & ~cut) | (1ull << 27);
        }
        if (flags & float_muladd_negate_product) {
            p ^= 1ull << 63;
        }
        if (flags & float_muladd_negate_c) {
            frs3 = float32_chs(frs3);
        }
        /* The adder: 26-bit significands; of the bits shifted out it keeps only "not zero",
           so after a cancellation the result can be one unit too small. */
        uint64_t c = float64_val(float32_to_float64(frs3, st));
        bool cz = float32_is_zero(frs3);
        int s1 = p >> 63, s2 = c >> 63, e1 = (p >> 52) & 2047, e2 = (c >> 52) & 2047;
        uint32_t m1 = (1u << 25) | ((p >> 27) & 0x1ffffff), m2 = (1u << 25) | ((c >> 27) & 0x1ffffff);
        bool big1 = cz || e1 > e2;
        bool abs1 = big1 || (e1 == e2 && m1 > m2);
        int shift = abs(e1 - e2), e = big1 ? e1 : e2, sign = abs1 ? s1 : s2;
        int64_t x = big1 ? m1 : m2, y = big1 ? m2 : m1;
        bool scrap = false;
        if (cz) {
            y = 0;
        } else if (shift >= 26) {
            y = 0;
            scrap = true;
        } else {
            scrap = (y & ((1ll << shift) - 1)) != 0;
            y >>= shift;
        }
        if (sign != (big1 ? s1 : s2)) {
            x = -x;
        }
        if (sign != (big1 ? s2 : s1)) {
            y = -y - scrap;
        }
        uint32_t sum = x + y;
        if (sum == 0) {
            sign = (s1 && s2) || ((s1 || s2) && get_float_rounding_mode(st) == float_round_down);
            return nanbox_s(env, make_float32((uint32_t)sign << 31));
        }
        int n = clz32(sum) - 5;
        sum <<= n;
        e = e - n + 1;
        scrap |= (sum & 3) != 0;
        uint64_t r = ((uint64_t)sign << 63) | ((uint64_t)e << 52)
            | ((uint64_t)((sum >> 2) & 0xffffff) << 28) | ((uint64_t)scrap << 27);
        return nanbox_s(env, float64_to_float32(make_float64(r), st));
    }
''' + a)
open(p, 'w').write(s)
PY
ninja -C build -j 4 qemu-riscv32 > /tmp/ninja.log 2>&1 || { tail -20 /tmp/ninja.log; exit 1; }
mkdir -p /work/sim/build && cp build/qemu-riscv32 /work/sim/build/qemu-riscv32-vex && echo "built sim/build/qemu-riscv32-vex"
