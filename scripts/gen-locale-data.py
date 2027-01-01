#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Generate IronOS timezone, region and lunar tables from system tzdata and Babel."""
from datetime import date, timedelta
from zoneinfo import ZoneInfo
import os
import unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TAB = '/usr/share/zoneinfo/zone1970.tab'
ISO = '/usr/share/zoneinfo/iso3166.tab'

from babel import Locale
from babel.dates import get_timezone_location

zh = Locale.parse('zh_CN')
en = Locale.parse('en_US')


def ascii_fold(s):
    s = s.replace('\u2019', "'").replace('\u2018', "'").replace('\u2013', '-').replace('\u2014', '-')
    s = unicodedata.normalize('NFKD', s).encode('ascii', 'ignore').decode('ascii')
    return s or 'Unknown'


def cstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


rows = []
for line in open(TAB, encoding='utf-8'):
    if not line.strip() or line.startswith('#'):
        continue
    p = line.rstrip('\n').split('\t')
    codes = p[0].split(',')
    zone = p[2]
    rows.append((codes, zone))

iso_rows = []
for line in open(ISO, encoding='utf-8'):
    if not line.strip() or line.startswith('#'):
        continue
    code, name = line.rstrip('\n').split('\t', 1)
    iso_rows.append((code, name))

# Preferred zone for countries with several zones (capital / most used).
PREFER = {
    'CN': 'Asia/Shanghai', 'US': 'America/New_York', 'RU': 'Europe/Moscow',
    'CA': 'America/Toronto', 'AU': 'Australia/Sydney', 'BR': 'America/Sao_Paulo',
    'ID': 'Asia/Jakarta', 'MX': 'America/Mexico_City', 'AR': 'America/Argentina/Buenos_Aires',
    'KZ': 'Asia/Almaty', 'UA': 'Europe/Kyiv', 'DE': 'Europe/Berlin',
    'CL': 'America/Santiago', 'NZ': 'Pacific/Auckland', 'EC': 'America/Guayaquil',
    'ES': 'Europe/Madrid', 'PT': 'Europe/Lisbon', 'GB': 'Europe/London',
    'FR': 'Europe/Paris', 'IT': 'Europe/Rome', 'JP': 'Asia/Tokyo', 'KR': 'Asia/Seoul',
    'IN': 'Asia/Kolkata', 'PK': 'Asia/Karachi', 'BD': 'Asia/Dhaka',
    'IR': 'Asia/Tehran', 'TR': 'Europe/Istanbul', 'EG': 'Africa/Cairo',
    'ZA': 'Africa/Johannesburg', 'NG': 'Africa/Lagos', 'KE': 'Africa/Nairobi',
    'MA': 'Africa/Casablanca', 'DZ': 'Africa/Algiers', 'GL': 'America/Nuuk',
    'MY': 'Asia/Kuala_Lumpur', 'PH': 'Asia/Manila', 'TH': 'Asia/Bangkok',
    'VN': 'Asia/Ho_Chi_Minh', 'SG': 'Asia/Singapore', 'AE': 'Asia/Dubai',
    'SA': 'Asia/Riyadh', 'IL': 'Asia/Jerusalem', 'IQ': 'Asia/Baghdad',
    'PL': 'Europe/Warsaw', 'SE': 'Europe/Stockholm', 'NO': 'Europe/Oslo',
    'FI': 'Europe/Helsinki', 'DK': 'Europe/Copenhagen', 'NL': 'Europe/Amsterdam',
    'BE': 'Europe/Brussels', 'CH': 'Europe/Zurich', 'AT': 'Europe/Vienna',
    'CZ': 'Europe/Prague', 'GR': 'Europe/Athens', 'RO': 'Europe/Bucharest',
    'HU': 'Europe/Budapest', 'IE': 'Europe/Dublin', 'IS': 'Atlantic/Reykjavik',
    'CO': 'America/Bogota', 'PE': 'America/Lima', 'VE': 'America/Caracas',
    'PY': 'America/Asuncion', 'UY': 'America/Montevideo', 'BO': 'America/La_Paz',
    'CU': 'America/Havana', 'DO': 'America/Santo_Domingo', 'GT': 'America/Guatemala',
    'PA': 'America/Panama', 'CR': 'America/Costa_Rica', 'ET': 'Africa/Addis_Ababa',
    'TZ': 'Africa/Dar_es_Salaam', 'UG': 'Africa/Kampala', 'GH': 'Africa/Accra',
    'SD': 'Africa/Khartoum', 'LY': 'Africa/Tripoli', 'TN': 'Africa/Tunis',
    'CD': 'Africa/Kinshasa', 'AO': 'Africa/Luanda', 'MZ': 'Africa/Maputo',
    'ZW': 'Africa/Harare', 'ZM': 'Africa/Lusaka', 'AF': 'Asia/Kabul',
    'MM': 'Asia/Yangon', 'LK': 'Asia/Colombo', 'NP': 'Asia/Kathmandu',
    'MN': 'Asia/Ulaanbaatar', 'UZ': 'Asia/Tashkent', 'AZ': 'Asia/Baku',
    'GE': 'Asia/Tbilisi', 'AM': 'Asia/Yerevan', 'SY': 'Asia/Damascus',
    'JO': 'Asia/Amman', 'LB': 'Asia/Beirut', 'KW': 'Asia/Kuwait',
    'QA': 'Asia/Qatar', 'BH': 'Asia/Bahrain', 'OM': 'Asia/Muscat',
    'YE': 'Asia/Aden', 'KH': 'Asia/Phnom_Penh', 'LA': 'Asia/Vientiane',
    'PG': 'Pacific/Port_Moresby', 'FJ': 'Pacific/Fiji',
}
# Special DST rule ids.
def dst_rule(zone, codes):
    a = date(2027, 1, 1); b = date(2027, 7, 1)
    za = ZoneInfo(zone)
    oa = za.utcoffset(date(2027, 1, 1).replace(tzinfo=None) if False else __import__('datetime').datetime(2027,1,1)).total_seconds()
    ob = za.utcoffset(__import__('datetime').datetime(2027,7,1)).total_seconds()
    if oa == ob:
        return 0
    if zone.startswith('Europe/') or zone in ('Atlantic/Faroe', 'Atlantic/Madeira', 'Atlantic/Canary', 'Africa/Ceuta'):
        return 2  # EU
    if zone.startswith('Australia/'):
        return 3  # AU
    if zone in ('Pacific/Auckland', 'Pacific/Chatham'):
        return 4  # NZ
    if zone == 'America/Santiago':
        return 5  # Chile
    if zone.startswith('America/'):
        return 1  # US/Canada (approximation for DST-observing Americas)
    return 0


zlist = []
seen = set()
for codes, zone in rows:
    if zone in seen:
        continue
    seen.add(zone)
    zlist.append((zone, codes))
# add UTC explicitly
zlist.append(('UTC', []))
zlist.sort(key=lambda x: x[0])

zone_index = {}
zone_entries = []
for zone, codes in zlist:
    zone_index[zone] = len(zone_entries)
    za = ZoneInfo(zone)
    offs = []
    for mo in (1, 7):
        dt = __import__('datetime').datetime(2027, mo, 1, tzinfo=za)
        offs.append(int(dt.utcoffset().total_seconds() // 60))
    std = min(offs)
    rule = dst_rule(zone, codes)
    try:
        nz = get_timezone_location(zone, locale='zh_CN')
    except Exception:
        nz = zone
    try:
        ne = get_timezone_location(zone, locale='en_US')
    except Exception:
        ne = zone
    if not nz:
        nz = zone
    if not ne:
        ne = zone
    ne = ascii_fold(ne)
    zone_entries.append((zone, nz, ne, std, rule))

country_zone = {}
country_zones = {}
for codes, zone in rows:
    for c in codes:
        country_zones.setdefault(c, [])
        if zone not in country_zones[c]:
            country_zones[c].append(zone)
for code, name in iso_rows:
    zs = country_zones.get(code, [])
    pick = PREFER.get(code)
    if pick not in zs:
        pick = zs[0] if zs else 'UTC'
    country_zone[code] = zone_index[pick]

region_entries = []
for code, name in iso_rows:
    nz = zh.territories.get(code, name)
    ne = ascii_fold(en.territories.get(code, name))
    region_entries.append((code, nz, ne, country_zone[code]))

with open(os.path.join(ROOT, 'user/lib/io/io-timezone-data.c'), 'w', encoding='utf-8') as f:
    f.write('// SPDX-License-Identifier: GPL-2.0\n')
    f.write('#include <ironos/io/locale-data.h>\n\n')
    f.write('const int io_timezone_count = %d;\n' % len(zone_entries))
    f.write('const struct io_timezone io_timezones[] = {\n')
    for zone, nz, ne, std, rule in zone_entries:
        f.write('\t{ %s, %s, %s, %d, %d },\n' % (cstr(zone), cstr(nz), cstr(ne), std, rule))
    f.write('};\n')

with open(os.path.join(ROOT, 'user/lib/io/io-region-data.c'), 'w', encoding='utf-8') as f:
    f.write('// SPDX-License-Identifier: GPL-2.0\n')
    f.write('#include <ironos/io/locale-data.h>\n\n')
    f.write('const int io_region_count = %d;\n' % len(region_entries))
    f.write('const struct io_region io_regions[] = {\n')
    for code, nz, ne, zi in region_entries:
        f.write('\t{ %s, %s, %s, %d },\n' % (cstr(code), cstr(nz), cstr(ne), zi))
    f.write('};\n')

# Lunar table 1900..2100.
from lunardate import LunarDate
lunar = []
for y in range(1900, 2100):
    ny = None
    for off in range(0, 50):
        d = date(y, 1, 15) + timedelta(days=off)
        try:
            ld = LunarDate.fromSolarDate(d.year, d.month, d.day)
        except Exception:
            continue
        if ld.year == y and ld.month == 1 and ld.day == 1 and not ld.isLeapMonth:
            ny = d
            break
    if ny is None:
        raise SystemExit('no lunar new year %d' % y)
    if y < 2099:
        nyn = None
        for off in range(0, 50):
            d = date(y + 1, 1, 15) + timedelta(days=off)
            try:
                ld = LunarDate.fromSolarDate(d.year, d.month, d.day)
            except Exception:
                continue
            if ld.year == y + 1 and ld.month == 1 and ld.day == 1 and not ld.isLeapMonth:
                nyn = d
                break
        end = nyn
    else:
        end = ny + timedelta(days=354)
    months = []
    cur_key = None
    cur_len = 0
    leap_month = 0
    d = ny
    while d < end:
        ld = LunarDate.fromSolarDate(d.year, d.month, d.day)
        key = (ld.month, ld.isLeapMonth)
        if key != cur_key:
            if cur_key is not None:
                months.append((cur_key[0], cur_key[1], cur_len))
            cur_key = key
            cur_len = 0
            if ld.isLeapMonth:
                leap_month = ld.month
        cur_len += 1
        d += timedelta(days=1)
    if cur_key is not None:
        months.append((cur_key[0], cur_key[1], cur_len))
    bits = 0
    idx = 0
    for m, isleap, length in months:
        if length == 30:
            bits |= (1 << idx)
        idx += 1
    # pack: year 12 bits not needed; ny month/day 4+5 bits, leap month 4 bits, month bits 13 bits.
    pack = (ny.month & 0xF) | ((ny.day & 0x1F) << 4) | ((leap_month & 0xF) << 9) | ((bits & 0x1FFF) << 13)
    lunar.append((y, pack))

with open(os.path.join(ROOT, 'user/lib/io/io-lunar-data.c'), 'w', encoding='utf-8') as f:
    f.write('// SPDX-License-Identifier: GPL-2.0\n')
    f.write('#include <ironos/io/locale-data.h>\n\n')
    f.write('const int io_lunar_year_count = %d;\n' % len(lunar))
    f.write('const struct io_lunar_year io_lunar_years[] = {\n')
    for y, pack in lunar:
        f.write('\t{ %d, 0x%08xU },\n' % (y, pack))
    f.write('};\n')

print('zones', len(zone_entries), 'regions', len(region_entries), 'lunar', len(lunar))
for c in ['CN','US','DE','AU','CA','RU','BR']:
    zi = country_zone[c]
    print(c, zone_entries[zi][0], zone_entries[zi][3])
