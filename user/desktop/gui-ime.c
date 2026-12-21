/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Compact pinyin input method: Ctrl+Space toggles, ASCII letters compose a
 * syllable, digits or Space commit a candidate, Backspace edits, Esc
 * cancels.  The dictionary is intentionally small but covers the common
 * syllables used in desktop editing and terminal input.
 */
#include <ironos/io/console.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

struct ime_word {
	const char *pinyin;
	const char *candidates;
};

static const struct ime_word ime_words[] = {
	{ "ni", "你尼呢妮" },
	{ "hao", "好号浩豪" },
	{ "zhong", "中种重忠" },
	{ "guo", "国过果锅" },
	{ "wen", "文问温闻" },
	{ "jian", "间见件简" },
	{ "xi", "系西习希" },
	{ "tong", "统同通痛" },
	{ "shu", "输数书树" },
	{ "ru", "入如乳" },
	{ "fa", "发法罚" },
	{ "zhi", "制之只知" },
	{ "du", "度读独毒" },
	{ "shi", "是时十事" },
	{ "de", "的得地" },
	{ "le", "了乐" },
	{ "wo", "我握窝" },
	{ "men", "们门闷" },
	{ "ta", "他她它塔" },
	{ "shi", "是时十事" },
	{ "zai", "在再载" },
	{ "you", "有又由友" },
	{ "ren", "人认任仁" },
	{ "min", "民敏明" },
	{ "gong", "工公功共" },
	{ "zuo", "作做左座" },
	{ "ye", "业也夜叶" },
	{ "ye", "页业也" },
	{ "huo", "火或活" },
	{ "jian", "件建简见" },
	{ "mian", "面免棉" },
	{ "ban", "办版般半" },
	{ "fa", "发法" },
	{ "she", "设社射" },
	{ "zhi", "置制" },
	{ "bao", "包保报宝" },
	{ "guan", "管关观官" },
	{ "li", "理力立利" },
	{ "xue", "学雪血" },
	{ "xi", "习系" },
	{ "tong", "统同" },
	{ "wen", "文温" },
	{ "jian", "件间" },
	{ "ce", "策测侧" },
	{ "shi", "试是" },
	{ "kai", "开凯" },
	{ "fa", "发" },
	{ "bian", "编边变" },
	{ "ji", "辑机计记" },
	{ "qi", "器气其起" },
	{ "tu", "图土突" },
	{ "wang", "网往王忘" },
	{ "luo", "络落罗" },
	{ "wang", "网" },
	{ "luo", "络" },
	{ "yin", "音因引" },
	{ "shu", "输书数" },
	{ "ping", "屏平评" },
	{ "mu", "幕木目" },
	{ "chu", "出除初" },
	{ "li", "理力" },
	{ "hang", "行航" },
	{ "kong", "空控" },
	{ "dian", "电点店" },
	{ "nao", "脑闹" },
	{ "xian", "显线现" },
	{ "shi", "示是" },
	{ "yong", "用永" },
	{ "hu", "户护" },
	{ "jing", "镜静经" },
	{ "tai", "台太" },
	{ "jian", "键间见" },
	{ "pan", "盘判" },
	{ "qu", "区去取" },
	{ "dong", "动东" },
	{ "cheng", "成程城" },
	{ "xu", "序需许" },
	{ "zhuang", "装状" },
	{ "zai", "载在" },
	{ "peizhi", "配置" },
	{ "shezhi", "设置" },
	{ "wenjian", "文件" },
	{ "mulu", "目录" },
	{ "xieru", "写入" },
	{ "duqu", "读取" },
	{ "qidong", "启动" },
	{ "guanbi", "关闭" },
	{ "baocun", "保存" },
	{ "dakai", "打开" },
	{ "shuru", "输入" },
	{ "fanyi", "翻译" },
	{ "zhongwen", "中文" },
};

#define IME_WORDS (sizeof(ime_words) / sizeof(ime_words[0]))
#define IME_BUF 24

static int ime_enabled;
static char ime_buf[IME_BUF];
static int ime_len;
static const char *ime_candidates;
static int ime_candidate_count;

void gui_ime_reset(void)
{
	ime_len = 0;
	ime_buf[0] = '\0';
	ime_candidates = 0;
	ime_candidate_count = 0;
}

void gui_ime_toggle(void)
{
	ime_enabled = !ime_enabled;
	gui_ime_reset();
	gui_mark_dirty();
}

int gui_ime_active(void)
{
	return ime_enabled;
}

static int utf8_len(unsigned char c)
{
	if (c < 0x80)
		return 1;
	if ((c & 0xe0) == 0xc0)
		return 2;
	if ((c & 0xf0) == 0xe0)
		return 3;
	return 4;
}

static int utf8_count(const char *s)
{
	int n = 0;

	while (*s) {
		int l = utf8_len((unsigned char)*s);

		if (!l)
			break;
		s += l;
		n++;
	}
	return n;
}

static const char *utf8_at(const char *s, int idx)
{
	while (idx-- > 0 && *s)
		s += utf8_len((unsigned char)*s);
	return s;
}

static void ime_deliver(const char *text)
{
	if (top_win && top_win->visible && !top_win->minimized &&
	    top_win->app == APP_EDITOR && gui_editor_insert(text))
		return;
	if (term_win.visible && !term_win.minimized) {
		while (*text)
			io_tty_feed((unsigned char)*text++);
		gui_mark_terminal_dirty();
	}
}

static void ime_lookup(void)
{
	u32 i;

	for (i = 0; i < IME_WORDS; i++) {
		if (!strcmp(ime_words[i].pinyin, ime_buf)) {
			ime_candidates = ime_words[i].candidates;
			ime_candidate_count = utf8_count(ime_candidates);
			return;
		}
	}
	ime_candidates = 0;
	ime_candidate_count = 0;
}

static void ime_commit(const char *pick)
{
	ime_deliver(pick);
	gui_ime_reset();
	gui_mark_dirty();
}

int gui_ime_key(char c)
{
	if (!ime_enabled)
		return 0;
	if (c == 27) {
		gui_ime_reset();
		gui_mark_dirty();
		return 1;
	}
	if (c == '\b' || c == 127) {
		if (ime_len > 0)
			ime_buf[--ime_len] = '\0';
		else
			gui_ime_toggle();
		ime_lookup();
		gui_mark_dirty();
		return 1;
	}
	if (c >= '1' && c <= '9' && ime_candidates) {
		int idx = c - '1';

		if (idx < ime_candidate_count)
			ime_commit(utf8_at(ime_candidates, idx));
		return 1;
	}
	if (c == ' ' || c == '\n' || c == '\r') {
		if (ime_candidates && ime_candidate_count > 0)
			ime_commit(ime_candidates);
		else if (ime_len == 0) {
			ime_deliver(c == ' ' ? " " : "\n");
			gui_ime_reset();
		} else {
			ime_deliver(ime_buf);
			gui_ime_reset();
		}
		gui_mark_dirty();
		return 1;
	}
	if (c >= 'a' && c <= 'z') {
		if (ime_len + 1 < IME_BUF) {
			ime_buf[ime_len++] = c;
			ime_buf[ime_len] = '\0';
		}
		ime_lookup();
		gui_mark_dirty();
		return 1;
	}
	if (ime_len == 0 && (c == '\'' || c == ';'))
		return 0;
	if (ime_len > 0) {
		ime_deliver(ime_candidates ? ime_candidates : ime_buf);
		gui_ime_reset();
		/* Let non-letter punctuation fall through after committing. */
		return 0;
	}
	return 0;
}

void gui_ime_paint(void)
{
	int x = gui_scale_px(260);
	int y = (int)gfx_height() - TASKBAR_H - gui_scale_px(58);
	char line[160];
	int n;

	if (!ime_enabled)
		return;
	if (ime_len == 0 && !ime_candidates) {
		snprintf(line, sizeof(line), "IME 中");
		x = (int)gfx_width() - gui_scale_px(210);
		y = (int)gfx_height() - TASKBAR_H - gui_scale_px(26);
		gfx_text_size_transparent(x, y, line, COL_MUTED,
					  FONT_PX_CAPTION);
		return;
	}
	gui_fill_round_rect(x, y, gui_scale_px(360), gui_scale_px(48),
			    RADIUS_SM, COL_PANEL);
	gui_round_rect_outline(x, y, gui_scale_px(360), gui_scale_px(48),
			       RADIUS_SM, COL_BORDER, 1);
	n = snprintf(line, sizeof(line), "拼音 %s", ime_buf);
	if (ime_candidates && ime_candidate_count > 0) {
		int idx;

		for (idx = 0; idx < ime_candidate_count && idx < 6; idx++) {
			const char *p = utf8_at(ime_candidates, idx);
			int l = utf8_len((unsigned char)*p);
			char one[8];
			int pos;

			if (l > 5)
				l = 5;
			for (pos = 0; pos < l; pos++)
				one[pos] = p[pos];
			one[l] = '\0';
			n += snprintf(line + n, sizeof(line) - (size_t)n,
				      " %d.%s", idx + 1, one);
		}
	} else {
		snprintf(line + n, sizeof(line) - (size_t)n, " (无候选)");
	}
	gfx_text_size_transparent(x + gui_scale_px(10), y + gui_scale_px(14),
				  line, COL_TEXT, FONT_PX_BODY);
}
