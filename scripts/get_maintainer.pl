#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-2.0
use strict;
use warnings;
use File::Basename qw(dirname);
use Cwd qw(abs_path);

sub usage {
    my $name = $0;
    $name =~ s{.*/}{};
    print <<"USAGE";
Usage: $name [options] <patchfile>...
       $name [options] -f <path>...
Print maintainers for files changed by a patch.

Options:
  -f, --file            treat arguments as repository paths, not patches
  --to                  print only email addresses, comma separated
  --no-tree             accepted for compatibility; unused
  --no-git-fallback     accepted for compatibility; unused
  --no-rolestats        accepted for compatibility; unused
  -                     read a patch from stdin
  -h, --help            show this help
USAGE
}

my $to_only = 0;
my $file_mode = 0;
my @args;

while (@ARGV) {
    my $arg = shift @ARGV;
    if ($arg eq '--to') {
        $to_only = 1;
    } elsif ($arg eq '-f' || $arg eq '--file') {
        $file_mode = 1;
    } elsif ($arg =~ /^--file=(.+)$/) {
        $file_mode = 1;
        push @args, $1;
    } elsif ($arg =~ /^--(?:no-tree|no-git-fallback|no-rolestats)$/) {
        # no git history or source tree lookups are used
    } elsif ($arg eq '-h' || $arg eq '--help') {
        usage();
        exit 0;
    } elsif ($arg =~ /^-./ && $arg ne '-') {
        die "unknown option: $arg\n";
    } else {
        push @args, $arg;
    }
}

if (!@args) {
    usage();
    exit 1;
}

my $root = abs_path(dirname(abs_path($0)) . '/..');
my $maintainers_file = "$root/MAINTAINERS";
open my $mfh, '<', $maintainers_file or die "cannot open $maintainers_file: $!\n";

my (@entries, $cur);
while (my $line = <$mfh>) {
    $line =~ s/\r?\n$//;
    next if $line =~ /^\s*#/;
    if ($line =~ /^([A-Z][A-Z0-9 _\/.-]*?)\s*$/) {
        push @entries, $cur if $cur;
        $cur = { name => $1, m => [], l => [], f => [] };
        next;
    }
    if ($cur && $line =~ /^([MRLSF]):\s*(.*?)\s*$/) {
        my ($tag, $val) = ($1, $2);
        push @{ $cur->{m} }, $val if $tag eq 'M' || $tag eq 'R';
        push @{ $cur->{l} }, $val if $tag eq 'L';
        push @{ $cur->{f} }, $val if $tag eq 'F';
    }
}
push @entries, $cur if $cur;
close $mfh;
die "no entries in $maintainers_file\n" unless @entries;

my ($default) = grep { !@{ $_->{f} } } @entries;

sub read_input {
    my ($name) = @_;
    my $text;
    if ($name eq '-') {
        local $/;
        $text = <STDIN>;
    } else {
        open my $fh, '<:raw', $name or die "cannot open $name: $!\n";
        local $/;
        $text = <$fh>;
        close $fh;
    }
    return defined $text ? $text : '';
}

sub patch_paths {
    my ($text) = @_;
    $text =~ s/\r\n/\n/g;
    my @paths;
    while ($text =~ /^diff --git a\/.+? b\/(.+?)\s*$/mg) {
        push @paths, $1;
    }
    if (!@paths) {
        while ($text =~ /^\+\+\+ b\/(.+?)\s*$/mg) {
            push @paths, $1;
        }
    }
    return grep { $_ ne '/dev/null' } @paths;
}

sub match_pattern {
    my ($pattern, $path) = @_;
    $pattern =~ s/^\s+|\s+$//g;
    $pattern =~ s{^\./}{};
    return 1 if $pattern eq '*';
    return 0 if $pattern eq '';
    if ($pattern =~ m{/$}) {
        return index($path, $pattern) == 0 ? 1 : 0;
    }
    if ($pattern =~ /[*?]/) {
        my $re = '';
        for my $ch (split //, $pattern) {
            if ($ch eq '*') {
                $re .= '.*';
            } elsif ($ch eq '?') {
                $re .= '.';
            } else {
                $re .= quotemeta($ch);
            }
        }
        return $path =~ /^$re$/ ? 1 : 0;
    }
    return ($path eq $pattern || index($path, "$pattern/") == 0) ? 1 : 0;
}

sub parse_contact {
    my ($raw) = @_;
    if ($raw =~ /^(.*?)\s*<([^>]+)>/) {
        return ($1, $2);
    }
    if ($raw =~ /^\s*([^\s<>@]+@[^\s<>]+)\s*$/) {
        return ('', $1);
    }
    return ('', undef);
}

my @paths;
if ($file_mode) {
    for my $p (@args) {
        $p =~ s{\\}{/}g;
        $p =~ s{^\./}{};
        push @paths, $p;
    }
} else {
    for my $arg (@args) {
        push @paths, patch_paths(read_input($arg));
    }
}

my (%path_seen, @unique_paths);
for my $p (@paths) {
    if (!$path_seen{$p}++) {
        push @unique_paths, $p;
    }
}
if (!@unique_paths) {
    die "no changed files found\n";
}

my (@contacts, %contact_idx);
my (@lists, %list_idx);

for my $path (@unique_paths) {
    my @matched;
    for my $entry (@entries) {
        for my $pat (@{ $entry->{f} }) {
            if (match_pattern($pat, $path)) {
                push @matched, $entry;
                last;
            }
        }
    }
    push @matched, $default if !@matched && $default;

    for my $entry (@matched) {
        for my $raw (@{ $entry->{m} }) {
            my ($name, $email) = parse_contact($raw);
            my $key = defined $email ? lc $email : lc $raw;
            if (!exists $contact_idx{$key}) {
                $contact_idx{$key} = scalar @contacts;
                push @contacts, { raw => $raw, email => $email, roles => [] };
            }
            my $c = $contacts[ $contact_idx{$key} ];
            if (!grep { $_ eq $entry->{name} } @{ $c->{roles} }) {
                push @{ $c->{roles} }, $entry->{name};
            }
        }
        for my $raw (@{ $entry->{l} }) {
            my ($name, $email) = parse_contact($raw);
            my $key = defined $email ? lc $email : lc $raw;
            if (!exists $list_idx{$key}) {
                $list_idx{$key} = scalar @lists;
                push @lists, { raw => $raw, email => $email, roles => [] };
            }
            my $l = $lists[ $list_idx{$key} ];
            if (!grep { $_ eq $entry->{name} } @{ $l->{roles} }) {
                push @{ $l->{roles} }, $entry->{name};
            }
        }
    }
}

if ($to_only) {
    my @emails;
    for my $c (@contacts) {
        push @emails, $c->{email} if defined $c->{email};
    }
    for my $l (@lists) {
        push @emails, $l->{email} if defined $l->{email};
    }
    if (!@emails) {
        warn "no maintainer email found\n";
        exit 1;
    }
    print join(', ', @emails), "\n";
    exit 0;
}

for my $c (@contacts) {
    my $role = @{ $c->{roles} } ? ' (maintainer:' . join(', ', @{ $c->{roles} }) . ')' : '';
    print "$c->{raw}$role\n";
}
for my $l (@lists) {
    my $role = @{ $l->{roles} } ? ' (open list:' . join(', ', @{ $l->{roles} }) . ')' : '';
    my $raw = $l->{raw};
    $raw = "<" . $l->{email} . ">" if $raw !~ /<[^>]+>/ && defined $l->{email};
    print "$raw$role\n";
}
if (!@contacts && !@lists) {
    warn "no maintainer found\n";
    exit 1;
}
