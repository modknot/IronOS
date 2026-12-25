// SPDX-License-Identifier: GPL-2.0
#include <ironos/start.h>
#include <ironos/native.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <memory>
#include <map>
#include <unordered_map>

extern "C" __attribute__((noreturn)) void _start(struct ironos_start *start)
{
	(void)start;
	std::string s = "hello";
	s += " world";
	std::vector<int> v;
	for (int i = 0; i < 9; i++)
		v.push_back((i * 7) % 9);
	std::sort(v.begin(), v.end());
	std::map<int, int> m;
	for (int x : v)
		m[x] = x * x;
	std::unordered_map<std::string, int> um;
	um["iron"] = 7;
	um["os"] = 3;
	auto p = std::make_unique<int>(41 + 1);
	auto sp = std::make_shared<std::string>("shared");
	bool ok = s.size() == 11 && v.front() == 0 && v.back() == 8 &&
		  m.size() == 9 && m[8] == 64 && um["iron"] == 7 &&
		  um.size() == 2 && *p == 42 && *sp == "shared";
	std::printf("cxx_probe: %s len=%zu v0=%d v8=%d map=%zu p=%d %s\n",
		    s.c_str(), s.size(), v.front(), v.back(), m.size(), *p,
		    sp->c_str());
	std::printf("cxx_probe: %s\n", ok ? "PASS" : "FAIL");
	ironos_exit_code(ok ? 0 : 1);
}
