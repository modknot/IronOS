/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Codec discovery and output path. Walks the connection lists from each
 * output pin down to a DAC.
 */
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "hda-priv.h"

struct hda_widget hda_widgets[HDA_MAX_WIDGETS];
int hda_widget_count;

static void hda_get_subnodes(u8 nid, u8 *start, u32 *count)
{
	u32 value = hda_get_param(nid, HDA_PAR_NODE_COUNT);

	if (value == 0xffffffff) {
		*start = 0;
		*count = 0;
		return;
	}

	*start = (u8)((value >> 16) & 0x7f);
	*count = value & 0x7fff;
}

static u8 hda_widget_type(u32 cap)
{
	return (u8)((cap & HDA_WCAP_TYPE_MASK) >> HDA_WCAP_TYPE_SHIFT);
}

static int hda_get_connections(struct hda_widget *w)
{
	u32 value;
	u8 i;

	if (!(w->cap & HDA_WCAP_CONN_LIST))
		return 0;

	value = hda_get_param(w->nid, HDA_PAR_CONN_LIST_LEN);
	if (value == 0xffffffff)
		return -1;

	w->conn_len = (u8)(value & HDA_CONN_LEN_MASK);
	w->conn_long = !!(value & HDA_CONN_LONG);
	if (w->conn_len > 16)
		w->conn_len = 16;
	if (!w->conn_len)
		return 0;

	if (hda_verb(w->nid, HDA_VERB_GET_CONNECT_LIST, 0, &value) < 0)
		return -1;

	if (w->conn_long) {
		/*
		 * Long form returns two 16-bit node IDs per response.  The
		 * payload is the entry index, so fetch a fresh response for
		 * every pair.
		 */
		for (i = 0; i < w->conn_len; i += 2) {
			if (hda_verb(w->nid, HDA_VERB_GET_CONNECT_LIST,
				     i, &value) < 0)
				return -1;
			w->conn[i] = (u8)(value & 0xff);
			if (i + 1 < w->conn_len)
				w->conn[i + 1] = (u8)((value >> 16) & 0xff);
		}
	} else {
		for (i = 0; i < w->conn_len && i < 4; i++)
			w->conn[i] = (u8)((value >> (i * 8)) & 0xff);
	}

	return 0;
}

static struct hda_widget *hda_find_widget(u8 nid)
{
	int i;

	for (i = 0; i < hda_widget_count; i++) {
		if (hda_widgets[i].nid == nid)
			return &hda_widgets[i];
	}

	return 0;
}

/*
 * Walk a pin's connection list until a DAC is found.  The returned path
 * starts at the pin and ends at the DAC.
 */
static int hda_find_dac_path(u8 nid, int depth, u8 *path)
{
	struct hda_widget *w = hda_find_widget(nid);
	u8 i;

	if (!w || depth >= HDA_MAX_PATH)
		return 0;

	if (w->type == HDA_WID_AUD_OUT) {
		path[depth] = nid;
		return depth + 1;
	}

	if (!w->conn_len)
		return 0;

	for (i = 0; i < w->conn_len; i++) {
		int len = hda_find_dac_path(w->conn[i], depth + 1, path);

		if (len) {
			path[depth] = nid;
			return len;
		}
	}

	return 0;
}

static int hda_select_in_path(u8 parent, u8 child)
{
	struct hda_widget *w = hda_find_widget(parent);
	u8 i;

	if (!w || !w->conn_len)
		return -1;

	for (i = 0; i < w->conn_len; i++) {
		if (w->conn[i] == child) {
			hda_set(parent, HDA_VERB_SET_CONNECT_SEL, i);
			return 0;
		}
	}

	return -1;
}

static void hda_set_amp(u8 nid)
{
	u32 cap = hda_get_param(nid, HDA_PAR_WIDGET_CAP);
	u32 value;

	if (cap == 0xffffffff || !(cap & HDA_WCAP_OUT_AMP))
		return;

	value = HDA_AMP_SET_OUTPUT | HDA_AMP_SET_LEFT | HDA_AMP_SET_RIGHT;
	hda_set(nid, HDA_VERB_SET_AMP_GAIN_MUTE | ((value >> 8) & 0xff),
		0x7f);
}

static void hda_power_d0(u8 nid)
{
	hda_set(nid, HDA_VERB_SET_POWER_STATE, 0);
}

int hda_codec_probe(void)
{
	u8 start;
	u32 count;
	u8 i;
	u32 vendor;

	vendor = hda_get_param(0, HDA_PAR_VENDOR_ID);
	printk("hda: root vendor %08x\n", vendor);

	hda_get_subnodes(0, &start, &count);
	printk("hda: root subnodes start %u count %u\n", start, count);

	hda_afg = 0;
	for (i = 0; i < count && i < 8; i++) {
		u8 nid = (u8)(start + i);
		u32 ftype = hda_get_param(nid, HDA_PAR_FUNCTION_TYPE);

		printk("hda: root node %u function %08x\n", nid, ftype);
		if ((ftype & 0xff) == 1 && !hda_afg)
			hda_afg = nid;
	}

	if (!hda_afg) {
		printk("hda: no audio function group\n");
		return -1;
	}

	hda_get_subnodes(hda_afg, &start, &count);
	printk("hda: afg %u subnodes start %u count %u\n",
	       hda_afg, start, count);

	hda_widget_count = 0;
	for (i = 0; i < count && hda_widget_count < HDA_MAX_WIDGETS; i++) {
		struct hda_widget *w = &hda_widgets[hda_widget_count];
		u32 cap;
		u32 pin_cap;
		u32 config;

		memset(w, 0, sizeof(*w));
		w->nid = (u8)(start + i);
		cap = hda_get_param(w->nid, HDA_PAR_WIDGET_CAP);
		w->cap = cap;
		w->type = hda_widget_type(cap);

		pin_cap = 0;
		config = 0;
		if (w->type == HDA_WID_PIN) {
			pin_cap = hda_get_param(w->nid, HDA_PAR_PIN_CAP);
			hda_verb(w->nid, HDA_VERB_GET_CONFIG_DEFAULT, 0,
				 &config);
		}
		w->pin_cap = pin_cap;
		w->config = config;

		hda_get_connections(w);
		printk("hda: widget %u type %u cap %08x pin %08x cfg %08x conn %u%s\n",
		       w->nid, w->type, cap, pin_cap, config, w->conn_len,
		       w->conn_long ? " long" : "");
		hda_widget_count++;
	}

	return hda_widget_count ? 0 : -1;
}

/*
 * Pick the first output pin that reaches a DAC and program the whole
 * converter path: connection select, pin output enable, amplifier,
 * power state and the converter stream/format.
 */
int hda_codec_setup_output(void)
{
	int i;
	int j;

	for (i = 0; i < hda_widget_count; i++) {
		struct hda_widget *w = &hda_widgets[i];
		int len;
		u32 pinctl;

		if (w->type != HDA_WID_PIN ||
		    !(w->pin_cap & HDA_PINCAP_OUT))
			continue;

		len = hda_find_dac_path(w->nid, 0, hda_path);
		if (len <= 0)
			continue;

		hda_pin = w->nid;
		hda_dac = hda_path[len - 1];
		hda_path_len = len;

		for (j = 0; j + 1 < len; j++) {
			if (hda_select_in_path(hda_path[j],
					       hda_path[j + 1]) < 0)
				printk("hda: cannot select %u -> %u\n",
				       hda_path[j], hda_path[j + 1]);
		}

		pinctl = HDA_PINCTL_OUT;
		if (w->pin_cap & HDA_PINCAP_HP)
			pinctl |= HDA_PINCTL_HP;
		hda_set(hda_pin, HDA_VERB_SET_PIN_CONTROL, (u8)pinctl);
		if (w->pin_cap & HDA_PINCAP_EAPD)
			hda_set(hda_pin, HDA_VERB_SET_EAPD,
				HDA_EAPD_ENABLE);

		for (j = 0; j < len; j++) {
			hda_power_d0(hda_path[j]);
			hda_set_amp(hda_path[j]);
		}

		hda_set(hda_dac, HDA_VERB_SET_STREAM_FORMAT,
			HDA_FORMAT_48K_16B_STEREO);
		hda_set(hda_dac, HDA_VERB_SET_CHANNEL_STREAM,
			(HDA_STREAM_TAG << 4) | 0);

		printk("hda: output pin %u -> dac %u, path length %d\n",
		       hda_pin, hda_dac, hda_path_len);
		return 0;
	}

	printk("hda: no output pin with a DAC path\n");
	return -1;
}
