#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-2.0
use strict;
use warnings;
use File::Path qw(make_path);

my $out = 'build/patch-archive';
my $rev = 'HEAD';
my $limit = 0;
my $base_url = 'https://modknot.github.io/IronOS';

sub usage {
    my $name = $0;
    $name =~ s{.*/}{};
    print <<"USAGE";
Usage: $name [options]
Generate a public static patch archive from git history.

Options:
  --out=DIR       output directory (default: build/patch-archive)
  --rev=REV       git revision to archive (default: HEAD)
  --limit=N       archive only the newest N commits (default: all)
  --base-url=URL  public base URL (default: $base_url)
  -h, --help      show this help
USAGE
}

while (@ARGV) {
    my $arg = shift @ARGV;
    if ($arg eq '--out') {
        $out = shift @ARGV;
    } elsif ($arg =~ /^--out=(.+)$/) {
        $out = $1;
    } elsif ($arg eq '--rev') {
        $rev = shift @ARGV;
    } elsif ($arg =~ /^--rev=(.+)$/) {
        $rev = $1;
    } elsif ($arg eq '--limit') {
        $limit = shift @ARGV;
    } elsif ($arg =~ /^--limit=(\d+)$/) {
        $limit = $1;
    } elsif ($arg eq '--base-url') {
        $base_url = shift @ARGV;
    } elsif ($arg =~ /^--base-url=(.+)$/) {
        $base_url = $1;
    } elsif ($arg eq '-h' || $arg eq '--help') {
        usage();
        exit 0;
    } else {
        die "unknown option: $arg\n";
    }
}

die "--out is required\n" unless defined $out && $out ne '';
die "--rev is required\n" unless defined $rev && $rev ne '';
die "--limit must be a non-negative integer\n"
    unless defined $limit && $limit =~ /^\d+$/;
$base_url =~ s{/$}{};

sub git_capture {
    my (@args) = @_;
    open my $fh, '-|', 'git', @args or die "cannot run git: $!\n";
    binmode $fh;
    local $/;
    my $data = <$fh>;
    close $fh or die "git " . join(' ', @args) . " failed\n";
    return defined $data ? $data : '';
}

sub esc_html {
    my ($text) = @_;
    $text = '' unless defined $text;
    $text =~ s/&/&amp;/g;
    $text =~ s/</&lt;/g;
    $text =~ s/>/&gt;/g;
    $text =~ s/"/&quot;/g;
    $text =~ s/'/&#39;/g;
    return $text;
}

sub esc_xml {
    my ($text) = @_;
    return esc_html($text);
}

sub display_date {
    my ($iso) = @_;
    $iso = '' unless defined $iso;
    $iso =~ s/T/ /;
    $iso =~ s/([+-]\d\d):(\d\d)$/$1$2/;
    return $iso;
}

sub write_file {
    my ($path, $content) = @_;
    open my $fh, '>:raw', $path or die "cannot write $path: $!\n";
    print $fh $content;
    close $fh or die "cannot close $path: $!\n";
}

my @commits = grep { length } split /\n/, git_capture('rev-list', $rev);
die "no commits found for $rev\n" unless @commits;
if ($limit > 0 && @commits > $limit) {
    @commits = @commits[0 .. $limit - 1];
}

my @entries;
for my $sha (@commits) {
    my $meta = git_capture('show', '-s',
        '--format=%H%x1f%an%x1f%ae%x1f%aI%x1f%cI%x1f%s', $sha);
    $meta =~ s/\n$//;
    my ($full, $author, $email, $adate, $cdate, $subject) = split /\x1f/, $meta, 6;
    die "cannot parse metadata for $sha\n"
        unless defined $full && $full =~ /^[0-9a-f]{40,64}$/;

    my $message = git_capture('show', '-s', '--format=%B', $sha);
    $message =~ s/\s+$//;
    my $diff = git_capture('show', '--format=', '--patch', '--no-color',
        '--no-ext-diff', $sha);
    $diff =~ s/\s+$//;
    my $raw = git_capture('format-patch', '-1', '--stdout', '--root', $sha);
    $raw =~ s/\s+$//;
    $raw .= "\n";

    push @entries, {
        sha => $full,
        short => substr($full, 0, 12),
        author => $author,
        email => $email,
        adate => $adate,
        cdate => $cdate,
        subject => $subject,
        message => $message,
        diff => $diff,
        raw => $raw,
    };
}

make_path($out, "$out/patches");

my $style = <<'CSS';
:root {
	color-scheme: light dark;
	--bg: #f7f7f5;
	--panel: #ffffff;
	--text: #1f2328;
	--muted: #59636e;
	--border: #d0d7de;
	--link: #0969da;
	--code: #eff1f3;
}
@media (prefers-color-scheme: dark) {
	:root {
		--bg: #0d1117;
		--panel: #161b22;
		--text: #e6edf3;
		--muted: #8b949e;
		--border: #30363d;
		--link: #58a6ff;
		--code: #1f242c;
	}
}
* { box-sizing: border-box; }
body {
	margin: 0 auto;
	max-width: 980px;
	padding: 2rem 1rem 3rem;
	font: 16px/1.55 system-ui, -apple-system, "Segoe UI", sans-serif;
	background: var(--bg);
	color: var(--text);
}
a { color: var(--link); text-decoration: none; }
a:hover { text-decoration: underline; }
header { margin-bottom: 1.5rem; }
header a { font-weight: 650; color: var(--text); }
main, .panel {
	background: var(--panel);
	border: 1px solid var(--border);
	border-radius: 8px;
	padding: 1.25rem;
}
h1 { margin: 0 0 .6rem; font-size: 1.7rem; line-height: 1.25; }
h2 { margin: 1.5rem 0 .6rem; font-size: 1.15rem; }
.meta { color: var(--muted); font-size: .92rem; }
pre {
	overflow-x: auto;
	padding: 1rem;
	border: 1px solid var(--border);
	border-radius: 6px;
	background: var(--code);
	font: 13px/1.45 ui-monospace, SFMono-Regular, Consolas, monospace;
}
code { font-family: ui-monospace, SFMono-Regular, Consolas, monospace; }
input[type="search"] {
	width: 100%;
	padding: .65rem .8rem;
	margin: 1rem 0;
	border: 1px solid var(--border);
	border-radius: 6px;
	background: var(--bg);
	color: var(--text);
	font: inherit;
}
ul.patches { list-style: none; margin: 0; padding: 0; }
ul.patches li {
	padding: .75rem 0;
	border-top: 1px solid var(--border);
}
ul.patches li:first-child { border-top: 0; }
ul.patches .subject { font-weight: 600; }
ul.patches .links { white-space: nowrap; }
footer { margin-top: 1.5rem; color: var(--muted); font-size: .9rem; }
CSS
write_file("$out/style.css", $style);

my @items;
my @atom;
my @all_raw;
for my $entry (@entries) {
    my $sha = $entry->{sha};
    my $short = $entry->{short};
    my $subject = $entry->{subject};
    my $esc_subject = esc_html($subject);
    my $esc_message = esc_html($entry->{message});
    my $esc_diff = esc_html($entry->{diff});
    my $esc_author = esc_html($entry->{author});
    my $esc_email = esc_html($entry->{email});
    my $date = display_date($entry->{adate});
    my $esc_date = esc_html($date);
    my $page_url = "$base_url/patches/$sha.html";
    my $raw_url = "$base_url/patches/$sha.patch";

    write_file("$out/patches/$sha.patch", $entry->{raw});
    my $page = <<"HTML";
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>$esc_subject - IronOS patch archive</title>
<link rel="stylesheet" href="../style.css">
<link rel="alternate" type="application/atom+xml" title="IronOS patch archive" href="../atom.xml">
</head>
<body>
<header><a href="../index.html">IronOS patch archive</a></header>
<main>
<h1>$esc_subject</h1>
<p class="meta">Commit <code>$sha</code> · $esc_author &lt;$esc_email&gt; · $esc_date</p>
<p><a href="../patches/$sha.patch">Download patch (mbox)</a> ·
<a href="../index.html">Back to index</a></p>
<h2>Commit message</h2>
<pre class="message">$esc_message</pre>
<h2>Diff</h2>
<pre class="diff">$esc_diff</pre>
</main>
<footer>Generated from <a href="https://github.com/modknot/IronOS">modknot/IronOS</a>.</footer>
</body>
</html>
HTML
    write_file("$out/patches/$sha.html", $page);

    my $search_text = lc "$subject $entry->{author} $short $sha";
    $search_text = esc_html($search_text);
    push @items, <<"ITEM";
<li data-text="$search_text">
<div class="subject"><a href="patches/$sha.html">$esc_subject</a></div>
<div class="meta">$short · $esc_author · $esc_date ·
<span class="links"><a href="patches/$sha.patch">patch</a></span></div>
</li>
ITEM
    push @all_raw, $entry->{raw};

    push @atom, <<"ATOM";
<entry>
<title>$esc_subject</title>
<link href="$page_url" rel="alternate"/>
<id>$page_url</id>
<updated>$entry->{cdate}</updated>
<published>$entry->{adate}</published>
<author><name>$esc_author</name><email>$esc_email</email></author>
<summary>Commit $sha by $esc_author</summary>
</entry>
ATOM
}

my $items = join("\n", @items);
my $updated = @entries ? $entries[0]{cdate} : '1970-01-01T00:00:00Z';
my $index = <<"HTML";
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>IronOS patch archive</title>
<link rel="stylesheet" href="style.css">
<link rel="alternate" type="application/atom+xml" title="IronOS patch archive" href="atom.xml">
</head>
<body>
<header><a href="index.html">IronOS patch archive</a></header>
<main>
<h1>IronOS patch archive</h1>
<p class="meta">Public archive of commits on the IronOS main branch. Each entry has an
HTML page and a raw mbox patch for <code>git am</code>.</p>
<p><a href="all.mbox">Download all patches (mbox)</a> ·
<a href="atom.xml">Atom feed</a> ·
<a href="https://github.com/modknot/IronOS">Source repository</a></p>
<input id="filter" type="search" placeholder="Filter by subject, author, or commit"
aria-label="Filter patches">
<ul class="patches" id="patches">
$items
</ul>
</main>
<footer>Generated from <a href="https://github.com/modknot/IronOS">modknot/IronOS</a>.</footer>
<script>
const input = document.getElementById('filter');
if (input) {
	input.addEventListener('input', () => {
		const q = input.value.toLowerCase();
		for (const item of document.querySelectorAll('#patches li')) {
			item.style.display = item.dataset.text.includes(q) ? '' : 'none';
		}
	});
}
</script>
</body>
</html>
HTML
write_file("$out/index.html", $index);
write_file("$out/all.mbox", join('', reverse @all_raw));

my $atom_entries = join("\n", @atom);
my $atom = <<"XML";
<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
<title>IronOS patch archive</title>
<link href="$base_url/" rel="alternate"/>
<link href="$base_url/atom.xml" rel="self"/>
<id>$base_url/</id>
<updated>$updated</updated>
<author><name>IronOS contributors</name></author>
$atom_entries
</feed>
XML
write_file("$out/atom.xml", $atom);

print "archived " . scalar(@entries) . " commits into $out\n";
