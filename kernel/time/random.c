/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/random.h>
#include <kernel/timer.h>

static u64 rng_state;
static int rng_ready;
static int rng_rdrand;

static int cpu_has_rdrand(void)
{
	u32 a = 1, b, c, d;

	__asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
	return (c >> 30) & 1;
}

static int rdrand64(u64 *out)
{
	u64 v;
	u8 ok;

	__asm__ volatile("rdrand %0\n\tsetc %1"
			 : "=r"(v), "=qm"(ok) : : "cc");
	if (!ok)
		return 0;
	*out = v;
	return 1;
}

static u64 rng_mix(u64 x)
{
	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	return x * 0x2545f4914f6cdd1dULL;
}

static u64 rng_u64(void)
{
	u64 v;

	if (rng_rdrand && rdrand64(&v))
		return v;
	rng_ready = 1;
	rng_state = rng_mix(rng_state + timer_tsc_now() + get_jiffies());
	return rng_state;
}

void random_bytes(void *buf, size_t len)
{
	u8 *out = buf;

	if (!rng_ready) {
		rng_ready = 1;
		rng_rdrand = cpu_has_rdrand();
		rng_state = timer_tsc_now() ^ ((u64)get_jiffies() << 32) ^
			    0x9e3779b97f4a7c15ULL;
	}
	while (len) {
		u64 v = rng_u64();
		size_t n = len < sizeof(v) ? len : sizeof(v);

		for (size_t i = 0; i < n; i++)
			out[i] = (u8)(v >> (i * 8));
		out += n;
		len -= n;
	}
}
