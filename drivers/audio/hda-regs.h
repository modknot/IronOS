/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_HDA_REGS_H
#define _IRONOS_HDA_REGS_H

/* Controller registers. */
#define HDA_GCAP       0x00
#define HDA_GCTL       0x08
#define HDA_STATESTS   0x0e
#define HDA_INTCTL     0x20
#define HDA_INTSTS     0x24
#define HDA_CORBLBASE  0x40
#define HDA_CORBUBASE  0x44
#define HDA_CORBWP     0x48
#define HDA_CORBRP     0x4a
#define HDA_CORBCTL    0x4c
#define HDA_CORBSIZE   0x4e
#define HDA_RIRBLBASE  0x50
#define HDA_RIRBUBASE  0x54
#define HDA_RIRBWP     0x58
#define HDA_RINTCNT    0x5a
#define HDA_RIRBCTL    0x5c
#define HDA_RIRBSIZE   0x5e
#define HDA_BDLPL      0x78
#define HDA_BDLPU      0x7c
#define HDA_SD_BASE    0x80
#define HDA_SD_STRIDE  0x20

/* Stream descriptor registers, relative to HDA_SD_BASE. */
#define HDA_SD_CTL     0x00
#define HDA_SD_STS     0x03
#define HDA_SD_LPIB    0x04
#define HDA_SD_CBL     0x08
#define HDA_SD_LVI     0x0c
#define HDA_SD_FORMAT  0x12
#define HDA_SD_BDLPL   0x18
#define HDA_SD_BDLPU   0x1c

#define HDA_GCTL_RESET 0x00000001
#define HDA_CORBRP_RST 0x8000
#define HDA_RIRBWP_RST 0x8000
#define HDA_RING_RUN   0x02
#define HDA_SD_RESET   0x00000001
#define HDA_SD_RUN     0x00000002
#define HDA_SD_IOCE    0x00000004
#define HDA_SD_TAG     0x00100000

#endif /* _IRONOS_HDA_REGS_H */
