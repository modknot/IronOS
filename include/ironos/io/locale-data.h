/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_LOCALE_DATA_H
#define _IRONOS_IO_LOCALE_DATA_H

struct io_timezone {
	const char *id;
	const char *name_zh;
	const char *name_en;
	short std_offset;
	unsigned char dst_rule;
};

struct io_region {
	const char *code;
	const char *name_zh;
	const char *name_en;
	unsigned short tz_index;
};

struct io_lunar_year {
	unsigned short year;
	unsigned int pack;
};

extern const int io_timezone_count;
extern const struct io_timezone io_timezones[];
extern const int io_region_count;
extern const struct io_region io_regions[];
extern const int io_lunar_year_count;
extern const struct io_lunar_year io_lunar_years[];

#endif
