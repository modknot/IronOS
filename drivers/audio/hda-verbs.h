/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_HDA_VERBS_H
#define _IRONOS_HDA_VERBS_H

#define HDA_VERB_PARAMETERS          0xf00
#define HDA_VERB_GET_CONNECT_LIST    0xf02
#define HDA_VERB_GET_CONFIG_DEFAULT  0xf1c
#define HDA_VERB_SET_STREAM_FORMAT   0x200
#define HDA_VERB_SET_AMP_GAIN_MUTE   0x300
#define HDA_VERB_SET_CONNECT_SEL     0x701
#define HDA_VERB_SET_POWER_STATE     0x705
#define HDA_VERB_SET_CHANNEL_STREAM  0x706
#define HDA_VERB_SET_PIN_CONTROL     0x707
#define HDA_VERB_SET_EAPD            0x70c

#define HDA_PAR_VENDOR_ID       0x00
#define HDA_PAR_NODE_COUNT      0x04
#define HDA_PAR_FUNCTION_TYPE   0x05
#define HDA_PAR_WIDGET_CAP      0x09
#define HDA_PAR_PIN_CAP         0x0c
#define HDA_PAR_CONN_LIST_LEN   0x0e

#define HDA_WID_AUD_OUT   0
#define HDA_WID_AUD_MIX   2
#define HDA_WID_AUD_SEL   3
#define HDA_WID_PIN       4
#define HDA_WID_BEEP      7

#define HDA_WCAP_CONN_LIST (1 << 8)
#define HDA_WCAP_OUT_AMP   (1 << 2)
#define HDA_WCAP_TYPE_MASK (0xf << 20)
#define HDA_WCAP_TYPE_SHIFT 20
#define HDA_PINCAP_OUT      (1 << 4)
#define HDA_PINCAP_HP       (1 << 3)
#define HDA_PINCAP_EAPD     (1 << 16)
#define HDA_PINCTL_OUT      (1 << 6)
#define HDA_PINCTL_HP       (1 << 7)
#define HDA_AMP_SET_OUTPUT  (1 << 15)
#define HDA_AMP_SET_LEFT    (1 << 13)
#define HDA_AMP_SET_RIGHT   (1 << 12)
#define HDA_CONN_LEN_MASK   0x7f
#define HDA_CONN_LONG       0x80

#define HDA_FORMAT_48K_16B_STEREO 0x0011
#define HDA_EAPD_ENABLE 0x02

#endif /* _IRONOS_HDA_VERBS_H */
