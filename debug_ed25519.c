#include <stdio.h>
#include "security/ed25519.c"

static void print_fe(const char *name, const fe value)
{
	u8 bytes[32];
	u32 i;

	fe_tobytes(bytes, value);
	printf("%s ", name);
	for (i = 0; i < 32; i++)
		printf("%02x", bytes[i]);
	puts("");
}

int main(void)
{
	fe a, b, c, one, two, three, inverse, product;
	struct ge_point point;
	u32 i;
	u8 public_key[32] = {
		0x6a, 0x56, 0x1a, 0x64, 0x8e, 0xbf, 0x18, 0x9c,
		0xb9, 0xb7, 0xf6, 0xe6, 0x27, 0xf5, 0x1c, 0x75,
		0x50, 0x93, 0x89, 0x63, 0x6e, 0x10, 0x16, 0xed,
		0xcd, 0xe7, 0xa8, 0xd5, 0xf8, 0x6b, 0xdd, 0xc7,
	};

	fe_one(one);
	fe_add(two, one, one);
	fe_add(three, two, one);
	fe_mul(product, two, three);
	print_fe("2*3", product);
	fe_square(product, two);
	print_fe("2^2", product);
	{
		u64 exponent[4] = {3, 0, 0, 0};

		fe_pow(product, two, exponent);
		print_fe("2^3", product);
	}
	{
		fe pm1, two_field, pm2;

		fe_copy(pm1, ed25519_p);
		fe_sub(pm1, pm1, one);
		{
			u32 t[FE_LIMBS];

			for (i = 0; i < FE_LIMBS; i++)
				t[i] = ed25519_p[i] + 2 * ed25519_p[i] -
				       (i == 0);
			printf("t0=%u t1=%u t15=%u\n", t[0], t[1], t[15]);
			fe_normalize_u32(pm1, t);
		}
		print_fe("p-1", pm1);
		printf("p-1 limbs:");
		for (i = 0; i < FE_LIMBS; i++)
			printf(" %x", pm1[i]);
		puts("");
		fe_add(two_field, one, one);
		fe_mul(pm2, pm1, two_field);
		print_fe("p-1*2", pm2);
	}
	fe_invert(inverse, two);
	print_fe("inv2", inverse);
	fe_mul(product, two, inverse);
	print_fe("2*inv", product);
	printf("base decode %d\n", ge_frombytes(&point, ed25519_basepoint));
	print_fe("base x", point.x);
	print_fe("base y", point.y);
	printf("pub decode %d\n", ge_frombytes(&point, public_key));
	print_fe("pub x", point.x);
	print_fe("pub y", point.y);
	(void)a;
	(void)b;
	(void)c;
	return 0;
}
