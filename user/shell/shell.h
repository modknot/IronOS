/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHELL_INTERNAL_H
#define _IRONOS_SHELL_INTERNAL_H

#include <kernel/fs.h>
#include <kernel/mexi.h>
#include <kernel/types.h>

#define SHELL_LINE_MAX 256
#define SHELL_ARG_MAX 16

extern struct inode *shell_cwd;

void path_of(struct inode *inode, char *buf, size_t size);
int shell_parse_uint(const char *s, u32 *out);
u32 shell_join_args(int argc, char **argv, int first, char *buf, u32 size);

void cmd_help(void);
void cmd_uname(void);
void cmd_pwd(struct inode *cwd);
void cmd_cd(struct inode *cwd, int argc, char **argv);
void cmd_ls(struct inode *cwd, int argc, char **argv);
void cmd_cat(struct inode *cwd, int argc, char **argv);
void cmd_echo(struct inode *cwd, int argc, char **argv);
void cmd_mkdir(struct inode *cwd, int argc, char **argv);
void cmd_touch(struct inode *cwd, int argc, char **argv);
void cmd_rm(struct inode *cwd, int argc, char **argv);
void cmd_rmdir(struct inode *cwd, int argc, char **argv);
void cmd_kill(int argc, char **argv);
void cmd_sleep(int argc, char **argv);
void cmd_guiperf(int argc, char **argv);
void shell_job_start(u32 pid, const char *name);
void shell_job_prepare(void);
void shell_job_cancel(void);
int shell_fg_read(u32 pid, char *buf, size_t size);
void cmd_install(struct inode *cwd, int argc, char **argv);
void cmd_pkg(struct inode *cwd, int argc, char **argv);
void cmd_mexi_install(struct inode *cwd, const char *path);
int mexi_install_file(const char *path);
int mexi_archive_info(const char *path, struct mexi_archive_info *out);
void cmd_mexi_create(struct inode *cwd, const char *name,
		     const char *version, const char *manifest,
		     const char *output);
void cmd_pkg_fetch(const char *url, const char *sha256);
int pkg_fetch_to(const char *url, const char *sha256, const char *target);
void cmd_pkg_repo(struct inode *cwd, int argc, char **argv);
void cmd_pkg_repo_search(const char *term);
int pkg_repo_install(const char *name, const char *version);
int pkg_repo_show_entry(const char *name, const char *version);
void cmd_run(int argc, char **argv);
void cmd_stat(struct inode *cwd, int argc, char **argv);
void cmd_chmod(struct inode *cwd, int argc, char **argv);
void cmd_chown(struct inode *cwd, int argc, char **argv);
void cmd_id(void);
void cmd_umask(int argc, char **argv);
void cmd_label(struct inode *cwd, int argc, char **argv);
void cmd_policy(struct inode *cwd, int argc, char **argv);
void cmd_free(void);
void cmd_uptime(void);
void cmd_date(void);
void cmd_vmm(void);
void cmd_disk(void);
void cmd_fatls(void);
void cmd_fatcat(struct inode *cwd, int argc, char **argv);
void cmd_fatput(int argc, char **argv);
void cmd_fatfs(void);
void cmd_ntfsw(void);
void cmd_settings(int argc, char **argv);
void cmd_persist(void);
void cmd_log(void);
void cmd_pdata(int argc, char **argv);
void cmd_bootinfo(void);
void cmd_boottime(void);
void cmd_hw(void);
void cmd_user(int argc, char **argv);
void cmd_ps(void);
void cmd_hda(void);
void cmd_lock(void);
void cmd_beep(int argc, char **argv);
void cmd_play(int argc, char **argv);
void cmd_volume(int argc, char **argv);
void cmd_net(void);
void cmd_route(int argc, char **argv);
void cmd_ping(int argc, char **argv);
void cmd_ping6(int argc, char **argv);
void cmd_udp(int argc, char **argv);
void cmd_dhcp(int argc, char **argv);
void cmd_tcp(int argc, char **argv);
void cmd_dns(int argc, char **argv);
void cmd_poweroff(void);
void cmd_reboot(void);

#endif /* _IRONOS_SHELL_INTERNAL_H */
