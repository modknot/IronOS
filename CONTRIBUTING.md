# Contributing to IronOS

IronOS accepts patches by email. A patch is a `git format-patch` file made from a signed commit and applied by the maintainer with `git am`. GitHub pull requests are also accepted when every commit carries a `Signed-off-by:` line.

Public patch archive: <https://modknot.github.io/IronOS/>

## Public patch archive

`.github/workflows/patch-archive.yml` rebuilds the archive on every push to `main`. The site contains:

- `index.html`: searchable list of commits on `main`
- `patches/<commit>.html`: commit message and full diff
- `patches/<commit>.patch`: raw mbox patch for `git am`
- `all.mbox`: every archived commit in oldest-first order
- `atom.xml`: Atom feed for the newest commits

`scripts/patch-archive.pl` generates the site locally:

```
perl scripts/patch-archive.pl --out build/patch-archive
```

## 1. Install Git and mail tools

Debian / Ubuntu:

```
sudo apt-get update
sudo apt-get install -y git git-email perl
```

Fedora:

```
sudo dnf install -y git git-email perl
```

Windows: install Git for Windows and run every command below in Git Bash. The standard installer includes `git send-email` and Perl.

Verify that `git send-email` and Perl are present:

```
git send-email --help
perl -v
```

## 2. Configure your identity and SMTP

```
git config --global user.name "Your Name"
git config --global user.email "you@example.com"
git config --global sendemail.smtpServer smtp.example.com
git config --global sendemail.smtpServerPort 587
git config --global sendemail.smtpEncryption tls
git config --global sendemail.smtpUser "you@example.com"
git config --global sendemail.smtpPass "REPLACE_WITH_APP_PASSWORD"
git config --global sendemail.from "Your Name <you@example.com>"
git config --global sendemail.confirm auto
```

Replace every `example.com` value and the password before sending. Use an application password, not your normal account password.

| Provider | `sendemail.smtpServer` | Port | `sendemail.smtpEncryption` | Notes |
| --- | --- | --- | --- | --- |
| Gmail | `smtp.gmail.com` | `587` | `tls` | Requires 2-Step Verification and an App Password |
| Outlook / Microsoft 365 | `smtp.office365.com` (Outlook.com: `smtp-mail.outlook.com`) | `587` | `tls` | Use an app password when MFA is enabled; some tenants disable SMTP AUTH |
| Self-hosted SMTP | your mail host | `587` or `465` | `tls` or `ssl` | Use `none` only on a trusted localhost relay |

`smtpPass` is stored in plain text in `~/.gitconfig`. Remove it after sending if the machine is shared.

## 3. Clone and build

```
git clone https://github.com/modknot/IronOS.git
cd IronOS
git switch -c my-change
```

Make the change, then build and test according to [README.md](README.md). Host tests:

```
make test
```

## 4. Commit with Signed-off-by

Describe the change in the commit body and sign off with `-s`. `-s` adds a trailer using your configured name and email:

```
git add <changed-files>
git commit -s -F - <<'EOF'
kernel: add pipe timeout

Return -ETIMEDOUT when a pipe operation cannot make progress within the
configured deadline.
EOF
```

Check that the sign-off is present:

```
git log -1 --format='%B'
```

Expected last trailer:

```
Signed-off-by: Your Name <you@example.com>
```

To add a missing sign-off to the latest commit:

```
git commit --amend -s --no-edit
```

The `Signed-off-by:` line certifies the Developer Certificate of Origin. Code is licensed under GPL-2.0.

## 5. Generate patch files

```
mkdir -p out
git format-patch -o out origin/main..HEAD
```

One commit produces one file such as `out/0001-kernel-add-pipe-timeout.patch`. Every commit in a series must have its own `Signed-off-by:` line.

## 6. Check the patch

```
./scripts/checkpatch.pl --strict out/0001-*.patch
```

If Git Bash reports permission denied on Windows:

```
perl scripts/checkpatch.pl --strict out/0001-*.patch
```

Expected summary (the line count depends on the patch):

```
total: 0 errors, 0 warnings, 0 checks, 23 lines checked
out/0001-kernel-add-pipe-timeout.patch has no obvious style problems and is ready for submission.
```

The checker reports missing `Signed-off-by:`, missing commit descriptions, trailing whitespace, spaces used for C indentation, conflict markers, non-LF line endings, long source lines, and missing `SPDX-License-Identifier` headers on new code files.

## 7. Find the recipient

```
./scripts/get_maintainer.pl --no-tree out/0001-*.patch
```

Example output for a change under `kernel/`:

```
helloppe <13525123385@163.com> (maintainer:IRONOS CORE)
```

Print only the email address:

```
./scripts/get_maintainer.pl --no-tree --to out/0001-*.patch
```

Expected:

```
13525123385@163.com
```

`MAINTAINERS` lists the current maintainer address. No public mailing list exists yet; when one is created, add an `L:` line under the subsystem entry and `get_maintainer.pl` will print it as an open list.

## 8. Send a test copy to yourself

```
git send-email --to="$(git config user.email)" out/0001-*.patch
```

Open the received message and confirm:

- the subject is `[PATCH] kernel: add pipe timeout`;
- the body is plain text, not HTML;
- the commit message ends with `Signed-off-by: Your Name <you@example.com>`;
- the diff is readable and has no quoted HTML entities.

## 9. Send the patch to the maintainer

```
git send-email --to="$(./scripts/get_maintainer.pl --no-tree --to out/0001-*.patch)" out/0001-*.patch
```

Send plain-text patches only. Do not paste the patch into an HTML compose window.

## 10. Apply a patch with git am

For a self-test, save the received message as `self-test.eml` (raw message, not a forwarded copy) and apply it on a clean branch:

```
git fetch origin
git switch -c test-apply origin/main
git am self-test.eml
git log -1 --format='%h %s%n%b'
```

A multi-patch mailbox applies as a series:

```
git am mailbox.mbox
```

Expected output includes:

```
Applying: kernel: add pipe timeout
```

The applied commit keeps the original author, commit message, diff, and `Signed-off-by:` trailer.
