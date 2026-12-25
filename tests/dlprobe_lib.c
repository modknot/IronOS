/* SPDX-License-Identifier: GPL-2.0 */
extern int dlprobe_dep_mul(int a, int b);
extern int posix_host_symbol(void);

int dlprobe_value = 7;

__attribute__((constructor)) static void dlprobe_init(void)
{
	dlprobe_value = 0x55;
}

int dlprobe_add(int a, int b)
{
	return a + b;
}

int dlprobe_ctor_state(void)
{
	return dlprobe_value;
}

int dlprobe_use_dep(int a, int b)
{
	return dlprobe_dep_mul(a, b);
}

int dlprobe_call_host(void)
{
	return posix_host_symbol();
}

__thread int dlprobe_tls = 0x123;

int dlprobe_tls_get(void)
{
	return dlprobe_tls;
}

void dlprobe_tls_set(int value)
{
	dlprobe_tls = value;
}
