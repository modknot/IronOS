/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/audit.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>

#define POLICY_RULE_MAX 64
#define POLICY_TEXT_MAX 16384
#define POLICY_TOKEN_MAX 31
#define POLICY_PATH "/iron/cfg/ironos.policy"

struct policy_rule {
	char source[SECURITY_DOMAIN_MAX];
	char target[SECURITY_LABEL_MAX];
	u8 permissions;
};

static struct policy_rule policy_rules[POLICY_RULE_MAX];
static struct policy_rule parsed_policy[POLICY_RULE_MAX];
static u32 policy_rule_count;
static int policy_valid;

static int valid_token(const char *token, size_t length)
{
	size_t i;

	if (!length || length > POLICY_TOKEN_MAX)
		return 0;
	for (i = 0; i < length; i++) {
		char c = token[i];

		if (c == '*' && length != 1)
			return 0;
		if (!((c >= 'a' && c <= 'z') ||
		      (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') ||
		      c == '_' || c == '-' || c == '.' || c == '*'))
			return 0;
	}
	return 1;
}

static void copy_token(char *dst, size_t dst_size,
		       const char *src, size_t length)
{
	if (length >= dst_size)
		length = dst_size - 1;
	memcpy(dst, src, length);
	dst[length] = '\0';
}

static void add_builtin_rule(const char *source, const char *target,
			     u8 permissions)
{
	struct policy_rule *rule = &policy_rules[policy_rule_count++];

	strncpy(rule->source, source, sizeof(rule->source) - 1);
	strncpy(rule->target, target, sizeof(rule->target) - 1);
	rule->permissions = permissions;
}

void security_init(void)
{
	struct security_cred *cred;
	int ret;

	memset(policy_rules, 0, sizeof(policy_rules));
	policy_rule_count = 0;
	add_builtin_rule("sysadm_t", "*", MAY_READ | MAY_WRITE | MAY_EXEC);
	add_builtin_rule("user_t", "user_home_t", MAY_READ | MAY_WRITE | MAY_EXEC);
	add_builtin_rule("user_t", "public_content_t", MAY_READ | MAY_EXEC);
	add_builtin_rule("user_t", "unlabeled_t", MAY_READ | MAY_EXEC);
	policy_valid = 1;

	cred = security_current_cred();
	if (cred) {
		memset(cred, 0, sizeof(*cred));
		cred->uid = 0;
		cred->gid = 0;
		cred->caps = CAP_DAC_OVERRIDE | CAP_CHOWN | CAP_SETUID |
				     CAP_MAC_ADMIN | CAP_FOWNER;
		strncpy(cred->domain, "sysadm_t", sizeof(cred->domain) - 1);
		task_current()->umask = 0022;
	}
	ret = security_load_persistent_policy();
	if (ret < 0 && ret != -ENOENT) {
		if (policy_valid)
			(void)security_load_policy("", 0);
		printk("security: persistent policy load failed (%d)\n", ret);
	}
}

struct security_cred *security_current_cred(void)
{
	struct task *task = task_current();

	return task ? &task->cred : NULL;
}

int security_has_cap(u64 capability)
{
	struct security_cred *cred = security_current_cred();

	return cred && (cred->caps & capability) == capability;
}

u16 security_current_umask(void)
{
	struct task *task = task_current();

	return task ? task->umask & 0777 : 0022;
}

static int group_member(const struct security_cred *cred, u32 gid)
{
	u32 i;

	if (cred->gid == gid)
		return 1;
	for (i = 0; i < cred->group_count; i++) {
		if (cred->groups[i] == gid)
			return 1;
	}
	return 0;
}

static int dac_permission(const struct security_cred *cred,
			  const struct inode *inode, int requested)
{
	u16 bits;

	if (cred->caps & CAP_DAC_OVERRIDE) {
		if ((requested & MAY_EXEC) && !(inode->mode & 0111))
			return -EACCES;
		return 0;
	}

	if (cred->uid == inode->uid)
		bits = (inode->mode >> 6) & 7;
	else if (group_member(cred, inode->gid))
		bits = (inode->mode >> 3) & 7;
	else
		bits = inode->mode & 7;

	return (bits & requested) == requested ? 0 : -EACCES;
}

static int mac_permission(const struct security_cred *cred,
			  const struct inode *inode, int requested)
{
	u32 i;

	if (cred->caps & CAP_MAC_ADMIN)
		return 0;
	if (!policy_valid)
		return -EACCES;

	for (i = 0; i < policy_rule_count; i++) {
		const struct policy_rule *rule = &policy_rules[i];
		int source_match = !strcmp(rule->source, "*") ||
				   !strcmp(rule->source, cred->domain);
		int target_match = !strcmp(rule->target, "*") ||
				   !strcmp(rule->target, inode->label);

		if (source_match && target_match &&
		    (rule->permissions & requested) == requested)
			return 0;
	}
	return -EACCES;
}

int security_inode_permission(const struct inode *inode, int requested)
{
	struct security_cred *cred = security_current_cred();
	int ret;

	if (!inode || !cred || !requested ||
	    requested & ~(MAY_READ | MAY_WRITE | MAY_EXEC))
		return -EINVAL;
	ret = dac_permission(cred, inode, requested);
	if (ret < 0) {
		audit_log(AUDIT_PERM, cred->uid, task_current()->pid, ret,
			  "dac deny");
		return ret;
	}
	ret = mac_permission(cred, inode, requested);
	if (ret < 0)
		audit_log(AUDIT_PERM, cred->uid, task_current()->pid, ret,
			  "mac deny");
	return ret;
}

int security_mac_permission(const struct inode *inode, int requested)
{
	struct security_cred *cred = security_current_cred();

	if (!inode || !cred || !requested ||
	    requested & ~(MAY_READ | MAY_WRITE | MAY_EXEC))
		return -EINVAL;
	return mac_permission(cred, inode, requested);
}

static int parse_rule(const char *line, size_t length,
		      struct policy_rule *rule)
{
	const char *tokens[4];
	size_t token_lengths[4];
	size_t pos = 0;
	u32 count = 0;
	u8 permissions = 0;
	size_t i;

	while (pos < length) {
		while (pos < length && (line[pos] == ' ' || line[pos] == '\t' ||
					line[pos] == '\r'))
			pos++;
		if (pos == length || line[pos] == '#')
			break;
		if (count == ARRAY_SIZE(tokens))
			return -EINVAL;
		tokens[count] = line + pos;
		while (pos < length && line[pos] != ' ' && line[pos] != '\t' &&
		       line[pos] != '\r')
			pos++;
		token_lengths[count] = (size_t)(line + pos - tokens[count]);
		count++;
	}

	if (!count)
		return 1;
	if (count != 4 || token_lengths[0] != 5 ||
	    memcmp(tokens[0], "allow", 5) ||
	    !valid_token(tokens[1], token_lengths[1]) ||
	    !valid_token(tokens[2], token_lengths[2]) ||
	    token_lengths[3] > 3)
		return -EINVAL;

	for (i = 0; i < token_lengths[3]; i++) {
		switch (tokens[3][i]) {
		case 'r':
			permissions |= MAY_READ;
			break;
		case 'w':
			permissions |= MAY_WRITE;
			break;
		case 'x':
			permissions |= MAY_EXEC;
			break;
		default:
			return -EINVAL;
		}
	}
	if (!permissions)
		return -EINVAL;

	memset(rule, 0, sizeof(*rule));
	copy_token(rule->source, sizeof(rule->source),
		   tokens[1], token_lengths[1]);
	copy_token(rule->target, sizeof(rule->target),
		   tokens[2], token_lengths[2]);
	rule->permissions = permissions;
	return 0;
}

int security_load_policy(const char *text, size_t length)
{
	u32 parsed_count = 0;
	size_t line_start = 0;
	size_t i;

	if (!text || !security_has_cap(CAP_MAC_ADMIN))
		return -EPERM;
	if (length > POLICY_TEXT_MAX)
		goto invalid;

	memset(parsed_policy, 0, sizeof(parsed_policy));
	for (i = 0; i <= length; i++) {
		if (i != length && text[i] != '\n')
			continue;
		if (i > line_start) {
			int ret;

			if (parsed_count >= POLICY_RULE_MAX)
				goto invalid;
			ret = parse_rule(text + line_start, i - line_start,
					     &parsed_policy[parsed_count]);

			if (ret < 0)
				goto invalid;
			if (ret == 0) {
				parsed_count++;
			}
		}
		line_start = i + 1;
	}

	if (!parsed_count)
		goto invalid;

	memcpy(policy_rules, parsed_policy,
	       parsed_count * sizeof(parsed_policy[0]));
	policy_rule_count = parsed_count;
	policy_valid = 1;
	return 0;

invalid:
	memset(policy_rules, 0, sizeof(policy_rules));
	memset(parsed_policy, 0, sizeof(parsed_policy));
	policy_rule_count = 0;
	policy_valid = 0;
	printk("security: policy rejected; MAC access denied\n");
	return -EINVAL;
}

int security_policy_ready(void)
{
	return policy_valid;
}

int security_load_persistent_policy(void)
{
	struct inode *inode;
	char *text;
	ssize_t ret;
	int status;

	inode = vfs_lookup_path(POLICY_PATH, ramfs_root());
	if (!inode)
		return -ENOENT;
	if (!S_ISREG(inode->mode) || !inode->size ||
	    inode->size > POLICY_TEXT_MAX)
		return security_load_policy("", 0);
	text = kmalloc((size_t)inode->size);
	if (!text)
		return -ENOMEM;
	ret = vfs_read(inode, text, (size_t)inode->size, 0);
	if (ret != (ssize_t)inode->size) {
		status = ret < 0 ? (int)ret : -EIO;
	} else {
		status = security_load_policy(text, (size_t)inode->size);
	}
	kfree(text);
	return status;
}
