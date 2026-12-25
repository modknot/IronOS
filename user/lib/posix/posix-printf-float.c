/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-printf-internal.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define BN_LIMBS 128
#define DEC_CAP 1400

struct bn {
	uint32_t limb[BN_LIMBS];
	int n;
};

static void bn_from_u64(struct bn *b, uint64_t value)
{
	b->n = 0;
	while (value) {
		b->limb[b->n++] = (uint32_t)(value % 1000000000ULL);
		value /= 1000000000ULL;
	}
	if (!b->n)
		b->n = 1;
}

static void bn_mul_small(struct bn *b, uint32_t mul)
{
	uint64_t carry = 0;
	int i;

	for (i = 0; i < b->n; i++) {
		uint64_t v = (uint64_t)b->limb[i] * mul + carry;

		b->limb[i] = (uint32_t)(v % 1000000000ULL);
		carry = v / 1000000000ULL;
	}
	while (carry && b->n < BN_LIMBS) {
		b->limb[b->n++] = (uint32_t)(carry % 1000000000ULL);
		carry /= 1000000000ULL;
	}
}

static int append_uint(char *out, uint32_t value, int min_digits)
{
	char tmp[16];
	int n = 0;
	int i;

	do {
		tmp[n++] = (char)('0' + value % 10);
		value /= 10;
	} while (value);
	while (n < min_digits)
		tmp[n++] = '0';
	for (i = 0; i < n; i++)
		out[i] = tmp[n - 1 - i];
	return n;
}

static int bn_to_dec(const struct bn *b, char *out)
{
	int pos = 0;
	int i;

	pos += append_uint(out + pos, b->limb[b->n - 1], 1);
	for (i = b->n - 2; i >= 0; i--)
		pos += append_uint(out + pos, b->limb[i], 9);
	return pos;
}

static void append_ch(char *body, int *len, char c)
{
	body[(*len)++] = c;
}

static void append_exp(char *body, int *len, char ec, int exp, int min_digits)
{
	int mag;

	append_ch(body, len, ec);
	if (exp < 0) {
		append_ch(body, len, '-');
		mag = -exp;
	} else {
		append_ch(body, len, '+');
		mag = exp;
	}
	*len += append_uint(body + *len, (uint32_t)mag,
			    mag >= 100 ? 3 : min_digits);
}

static void round_fixed(char *dec, int *plen, int *pdp, int prec)
{
	int len = *plen;
	int dp = *pdp;
	int keep = dp + prec;
	int up = 0;
	int i;

	if (keep < 0)
		keep = 0;
	if (keep >= len)
		return;
	{
		char first = dec[keep];
		int rest = 0;
		char last = keep > 0 ? dec[keep - 1] : '0';

		for (i = keep + 1; i < len; i++) {
			if (dec[i] != '0') {
				rest = 1;
				break;
			}
		}
		if (first > '5' || (first == '5' &&
				    (rest || ((last - '0') & 1))))
			up = 1;
	}
	len = keep;
	if (up) {
		i = len - 1;
		while (i >= 0 && dec[i] == '9') {
			dec[i] = '0';
			i--;
		}
		if (i >= 0) {
			dec[i]++;
		} else {
			memmove(dec + 1, dec, (size_t)len);
			dec[0] = '1';
			len++;
			dp++;
		}
	}
	*plen = len;
	*pdp = dp;
}

static void build_sig(const char *dec, int len, int dp, int sig,
		      char *out, int *pe)
{
	int nz = 0;
	int i;
	int e;
	int up = 0;

	while (nz < len && dec[nz] == '0')
		nz++;
	e = dp - nz - 1;
	for (i = 0; i < sig; i++)
		out[i] = nz + i < len ? dec[nz + i] : '0';
	{
		char first = nz + sig < len ? dec[nz + sig] : '0';
		int rest = 0;
		char last = out[sig - 1];

		for (i = nz + sig + 1; i < len; i++) {
			if (dec[i] != '0') {
				rest = 1;
				break;
			}
		}
		if (first > '5' || (first == '5' &&
				    (rest || ((last - '0') & 1))))
			up = 1;
	}
	if (up) {
		i = sig - 1;
		while (i >= 0 && out[i] == '9') {
			out[i] = '0';
			i--;
		}
		if (i >= 0) {
			out[i]++;
		} else {
			out[0] = '1';
			for (i = 1; i < sig; i++)
				out[i] = '0';
			e++;
		}
	}
	*pe = e;
}

static int build_hex(double value, uint64_t bits, char conv, int has_prec,
		     int prec, char *body)
{
	int upper = conv == 'A';
	const char *hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	int expbits = (int)((bits >> 52) & 0x7ff);
	uint64_t frac = bits & ((1ULL << 52) - 1);
	uint64_t mant;
	int e2;
	int len = 0;
	int i;
	int digits = has_prec ? prec : 13;

	if (expbits == 0) {
		int top = 51;

		while (top >= 0 && !((frac >> top) & 1))
			top--;
		if (top < 0) {
			body[len++] = '0';
			body[len++] = upper ? 'X' : 'x';
			body[len++] = '0';
			if (digits > 0 || has_prec)
				body[len++] = '.';
			for (i = 0; i < digits; i++)
				body[len++] = '0';
			append_ch(body, &len, upper ? 'P' : 'p');
			append_ch(body, &len, '+');
			append_ch(body, &len, '0');
			return len;
		}
		mant = frac << (52 - top);
		e2 = top - 1074;
	} else {
		mant = (1ULL << 52) | frac;
		e2 = expbits - 1023;
	}
	body[len++] = '0';
	body[len++] = upper ? 'X' : 'x';
	body[len++] = '1';
	if (has_prec && prec == 0) {
		/* no point */
	} else {
		body[len++] = '.';
	}
	{
		int written = 0;
		uint64_t shifted = mant & ((1ULL << 52) - 1);

		if (has_prec) {
			int full = prec;
			int nibbles = full;

			for (i = 0; i < nibbles; i++) {
				int shift = 48 - (i % 13) * 4;
				unsigned d = i < 13 ?
					(unsigned)((shifted >> shift) & 0xf) : 0;

				body[len++] = hex[d];
				written++;
			}
			while (written < full) {
				body[len++] = '0';
				written++;
			}
		} else {
			for (i = 0; i < 13; i++) {
				int shift = 48 - i * 4;
				unsigned d = (unsigned)((shifted >> shift) & 0xf);

				body[len++] = hex[d];
			}
			while (len > 0 && body[len - 1] == '0')
				len--;
			if (len > 0 && body[len - 1] == '.')
				len--;
		}
	}
	append_exp(body, &len, upper ? 'P' : 'p', e2, 1);
	(void)value;
	return len;
}

static void emit_float(struct printf_out *o, const char *sign, int fin,
		       const char *body, int blen, int left, int zero, int width)
{
	int plen = sign ? 1 : 0;
	int total = plen + blen;
	int pad = width > total ? width - total : 0;

	if (!left && !(zero && fin))
		printf_out_repeat(o, ' ', pad);
	if (sign)
		printf_out_c(o, *sign);
	if (!left && zero && fin)
		printf_out_repeat(o, '0', pad);
	while (blen--)
		printf_out_c(o, *body++);
	if (left)
		printf_out_repeat(o, ' ', pad);
}

void printf_emit_float(struct printf_out *o, double value, char conv,
		       int left, int plus, int space, int zero, int alt,
		       int width, int prec, int has_prec)
{
	union {
		double d;
		uint64_t u;
	} bits;
	int negative;
	int expbits;
	uint64_t frac;
	uint64_t mantissa;
	int exp2;
	char sign_buf[2];
	const char *sign = 0;
	char dec[DEC_CAP];
	char sigbuf[512];
	char stack_body[1024];
	char *body = stack_body;
	int body_cap = (int)sizeof(stack_body);
	int blen = 0;
	int len;
	int dp;
	int k;
	int i;
	int upper = (conv == 'F' || conv == 'E' || conv == 'G' ||
		     conv == 'A');
	int finite = 1;

	bits.d = value;
	negative = (int)(bits.u >> 63);
	expbits = (int)((bits.u >> 52) & 0x7ff);
	frac = bits.u & ((1ULL << 52) - 1);
	if (negative)
		sign = "-";
	else if (plus)
		sign = "+";
	else if (space)
		sign = " ";
	(void)sign_buf;

	if (expbits == 0x7ff || (expbits == 0 && frac == 0)) {
		finite = expbits != 0x7ff;
		if (expbits == 0x7ff) {
			const char *word;

			if (frac)
				word = upper ? "NAN" : "nan";
			else
				word = upper ? "INF" : "inf";
			blen = (int)strlen(word);
			memcpy(body, word, (size_t)blen);
			emit_float(o, sign, 0, body, blen, left, zero, width);
			return;
		}
		/* zero */
		if (conv == 'f' || conv == 'F') {
			if (!has_prec)
				prec = 6;
			body[blen++] = '0';
			if (prec > 0) {
				if (blen + prec + 2 > body_cap) {
					body = malloc((size_t)prec + 32);
					if (!body)
						return;
					body_cap = prec + 32;
				}
				body[blen++] = '.';
				for (i = 0; i < prec; i++)
					body[blen++] = '0';
			} else if (alt) {
				body[blen++] = '.';
			}
		} else if (conv == 'e' || conv == 'E') {
			if (!has_prec)
				prec = 6;
			body[blen++] = '0';
			if (prec > 0 || alt)
				body[blen++] = '.';
			for (i = 0; i < prec; i++)
				body[blen++] = '0';
			append_exp(body, &blen, upper ? 'E' : 'e', 0, 2);
		} else if (conv == 'g' || conv == 'G') {
			int p = has_prec ? prec : 6;

			if (p <= 0)
				p = 1;
			body[blen++] = '0';
			if (alt) {
				body[blen++] = '.';
				for (i = 0; i < p - 1; i++)
					body[blen++] = '0';
			}
		} else {
			body[blen++] = '0';
			body[blen++] = upper ? 'X' : 'x';
			body[blen++] = '0';
			append_exp(body, &blen, upper ? 'P' : 'p', 0, 1);
		}
		emit_float(o, sign, 1, body, blen, left, zero, width);
		return;
	}

	if (conv == 'a' || conv == 'A') {
		blen = build_hex(value, bits.u, conv, has_prec, prec, body);
		emit_float(o, sign, 1, body, blen, left, zero, width);
		return;
	}

	{
		struct bn bn;

		if (expbits == 0)
			mantissa = frac;
		else
			mantissa = (1ULL << 52) | frac;
		exp2 = expbits == 0 ? -1074 : expbits - 1023 - 52;
		if (exp2 < 0) {
			k = -exp2;
			bn_from_u64(&bn, mantissa);
			for (i = 0; i < k; i++)
				bn_mul_small(&bn, 5);
		} else {
			k = 0;
			bn_from_u64(&bn, mantissa);
			for (i = 0; i < exp2; i++)
				bn_mul_small(&bn, 2);
		}
		len = bn_to_dec(&bn, dec);
		if (!k) {
			dp = len;
		} else {
			int point = len - k;

			if (point <= 0) {
				int lead = -point;

				memmove(dec + lead, dec, (size_t)len);
				for (i = 0; i < lead; i++)
					dec[i] = '0';
				len += lead;
				dp = 0;
			} else {
				dp = point;
			}
		}
	}

	if (conv == 'f' || conv == 'F') {
		if (!has_prec)
			prec = 6;
		if (len + prec + 32 > body_cap) {
			if (body != stack_body)
				free(body);
			body = malloc((size_t)len + (size_t)prec + 32);
			if (!body)
				return;
			body_cap = len + prec + 32;
		}
		round_fixed(dec, &len, &dp, prec);
		if (dp == 0)
			body[blen++] = '0';
		for (i = 0; i < dp; i++)
			body[blen++] = i < len ? dec[i] : '0';
		if (prec > 0 || alt)
			body[blen++] = '.';
		for (i = 0; i < prec; i++)
			body[blen++] = dp + i < len ? dec[dp + i] : '0';
	} else if (conv == 'e' || conv == 'E') {
		int sig = (has_prec ? prec : 6) + 1;
		int e;
		char *sb = sigbuf;

		if (!has_prec)
			prec = 6;
		if (sig > (int)sizeof(sigbuf)) {
			if (body != stack_body)
				free(body);
			body = malloc((size_t)sig + 64);
			if (!body)
				return;
			body_cap = sig + 64;
			sb = malloc((size_t)sig);
			if (!sb) {
				if (body != stack_body)
					free(body);
				return;
			}
		}
		build_sig(dec, len, dp, sig, sb, &e);
		if (blen + sig + 32 > body_cap) {
			body = malloc((size_t)sig + 64);
			body_cap = sig + 64;
			if (!body) {
				if (sb != sigbuf)
					free(sb);
				return;
			}
		}
		body[blen++] = sb[0];
		if (prec > 0 || alt)
			body[blen++] = '.';
		for (i = 1; i < sig; i++)
			body[blen++] = sb[i];
		append_exp(body, &blen, upper ? 'E' : 'e', e, 2);
		if (sb != sigbuf)
			free(sb);
	} else {
		int p = has_prec ? prec : 6;
		int e;
		char *sb = sigbuf;

		if (p <= 0)
			p = 1;
		if (p > (int)sizeof(sigbuf)) {
			if (body != stack_body)
				free(body);
			body = malloc((size_t)p + 64);
			body_cap = p + 64;
			if (!body)
				return;
			sb = malloc((size_t)p);
			if (!sb) {
				if (body != stack_body)
					free(body);
				return;
			}
		}
		build_sig(dec, len, dp, p, sb, &e);
		if (blen + p + 32 > body_cap) {
			if (body != stack_body)
				free(body);
			body = malloc((size_t)p + 64);
			body_cap = p + 64;
			if (!body) {
				if (sb != sigbuf)
					free(sb);
				return;
			}
		}
		if (e < -4 || e >= p) {
			int frac_len = p - 1;
			int end = p;

			if (!alt) {
				while (end > 1 && sb[end - 1] == '0')
					end--;
			}
			body[blen++] = sb[0];
			if (end > 1 || alt) {
				body[blen++] = '.';
				for (i = 1; i < end; i++)
					body[blen++] = sb[i];
				while (i < p) {
					body[blen++] = '0';
					i++;
				}
			}
			(void)frac_len;
			append_exp(body, &blen, upper ? 'E' : 'e', e, 2);
		} else {
			int frac_len = p - 1 - e;
			int start_zero = 0;

			if (e >= 0) {
				for (i = 0; i <= e; i++)
					body[blen++] = i < p ? sb[i] : '0';
			} else {
				body[blen++] = '0';
				start_zero = -e - 1;
			}
			{
				int frac_start = blen;
				int digit_idx = e >= 0 ? e + 1 : 0;
				int z;

				if (frac_len > 0 || alt)
					body[blen++] = '.';
				for (z = 0; z < start_zero; z++)
					body[blen++] = '0';
				for (i = 0; i < p - digit_idx; i++)
					body[blen++] = sb[digit_idx + i];
				if (!alt) {
					while (blen > frac_start + 1 &&
					       body[blen - 1] == '0')
						blen--;
					if (blen > frac_start &&
					    body[blen - 1] == '.')
						blen--;
				}
				if (frac_len < 0)
					blen = frac_start;
			}
		}
		if (sb != sigbuf)
			free(sb);
	}
	emit_float(o, sign, finite, body, blen, left, zero, width);
	if (body != stack_body)
		free(body);
}
