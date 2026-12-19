#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-2.0
use strict;
use warnings;

my $strict = 0;
my $max_line_length = 100;
my @inputs;

sub usage {
    my $name = $0;
    $name =~ s{.*/}{};
    print <<"USAGE";
Usage: $name [options] <patchfile>...
Check patches produced by git format-patch for IronOS style rules.

Options:
  --strict              enable extra alignment checks
  --no-tree             accepted for compatibility; unused
  --max-line-length=N   maximum added line length (default 100)
  -                     read the patch from stdin
  -h, --help            show this help
USAGE
}

while (@ARGV) {
    my $arg = shift @ARGV;
    if ($arg eq '--strict') {
        $strict = 1;
    } elsif ($arg eq '--no-tree') {
        # no tree access is used; keep the option for command-line compatibility
    } elsif ($arg =~ /^--max-line-length=(\d+)$/) {
        $max_line_length = $1;
    } elsif ($arg eq '--max-line-length') {
        $max_line_length = shift @ARGV;
        die "invalid line length\n" unless defined $max_line_length && $max_line_length =~ /^\d+$/;
    } elsif ($arg eq '-h' || $arg eq '--help') {
        usage();
        exit 0;
    } elsif ($arg =~ /^-./ && $arg ne '-') {
        die "unknown option: $arg\n";
    } else {
        push @inputs, $arg;
    }
}

if (!@inputs) {
    usage();
    exit 1;
}

sub expanded_length {
    my ($text) = @_;
    my $col = 0;
    for my $ch (split //, $text) {
        if ($ch eq "\t") {
            $col = ($col + 8) & ~7;
        } else {
            $col++;
        }
    }
    return $col;
}

sub is_code_file {
    my ($path) = @_;
    my $base = $path;
    $base =~ s{.*/}{};
    return 1 if $path =~ /\.(?:c|h|S|s|rs|sh|pl|ld|lds)$/;
    return 1 if $base eq 'Makefile' || $base eq 'Kconfig';
    return 0;
}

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

sub check_message {
    my ($lines, $input_name, $msg_no, $stats) = @_;
    my $errors = 0;
    my $warnings = 0;
    my $checks = 0;

    my $emit = sub {
        my ($level, $message, $location, $excerpt) = @_;
        print "$level: $message\n";
        print "$location\n" if defined $location && $location ne '';
        print "$excerpt\n" if defined $excerpt && $excerpt ne '';
        print "\n";
        $errors++ if $level eq 'ERROR';
        $warnings++ if $level eq 'WARNING';
        $checks++ if $level eq 'CHECK';
    };

    my $msg_loc = $msg_no > 1
        ? sprintf('#%d: %s:', $msg_no, $input_name)
        : sprintf('#1: %s:', $input_name);

    my %hdr;
    my $i = 0;
    while ($i < @$lines) {
        my $line = $lines->[$i];
        last if $line eq '';
        if ($line =~ /^([A-Za-z0-9-]+):\s*(.*)$/) {
            my ($key, $val) = (lc $1, $2);
            $i++;
            while ($i < @$lines && $lines->[$i] =~ /^[ \t]+(.*)$/) {
                $val .= ' ' . $1;
                $i++;
            }
            $hdr{$key} = $val unless exists $hdr{$key};
        } else {
            last;
        }
    }
    $i++ if $i < @$lines && $lines->[$i] eq '';

    my $subject = defined $hdr{subject} ? $hdr{subject} : '';
    my $clean_subject = $subject;
    $clean_subject =~ s/^\s*(?:\[[^\]]*\]\s*)+//;
    $clean_subject =~ s/^\s+|\s+$//g;

    if ($clean_subject eq '') {
        $emit->('ERROR', 'Missing commit subject', $msg_loc, '');
    } else {
        if (expanded_length($clean_subject) > 72) {
            $emit->('WARNING', 'commit subject is longer than 72 characters', $msg_loc, $subject);
        }
        if ($clean_subject =~ /\.\s*$/) {
            $emit->('WARNING', 'commit subject should not end with a period', $msg_loc, $subject);
        }
        if ($strict && $clean_subject =~ /^(?:fixup|squash|WIP)!?:/i) {
            $emit->('WARNING', 'temporary commit subject prefix', $msg_loc, $subject);
        }
    }

    my $diff_start = -1;
    for my $j ($i .. $#$lines) {
        if ($lines->[$j] =~ /^diff --git /) {
            $diff_start = $j;
            last;
        }
    }
    my $body_end = $diff_start >= 0 ? $diff_start : scalar(@$lines);
    my @body;
    for my $j ($i .. $body_end - 1) {
        last if $lines->[$j] =~ /^---\s*$/;
        push @body, [ $j + 1, $lines->[$j] ];
    }

    my @sob_lines = grep { $_->[1] =~ /^Signed-off-by:\s+.+\s+<[^>]+>\s*$/ } @body;
    if (!@sob_lines) {
        $emit->('ERROR', 'Missing Signed-off-by: line(s)', $msg_loc, '');
    }

    my $trailer_re = qr/^(?:Signed-off-by|Reviewed-by|Acked-by|Tested-by|
        Reported-by|Suggested-by|Fixes|Link|Cc):/ix;
    my @desc_lines = grep {
        $_->[1] =~ /\S/ && $_->[1] !~ $trailer_re
    } @body;
    if (!@desc_lines) {
        $emit->('WARNING', 'Missing commit description - Add an appropriate one', $msg_loc, '');
    }

    for my $entry (@body) {
        my ($line_no, $text) = @$entry;
        if ($text =~ /[ \t]+$/) {
            my $loc = sprintf('#%d: %s:', $line_no, $input_name);
            $emit->('WARNING', 'trailing whitespace in commit message', $loc, $text);
        }
        if (expanded_length($text) > 75) {
            my $loc = sprintf('#%d: %s:', $line_no, $input_name);
            $emit->('WARNING', 'commit message line over 75 characters', $loc, $text);
        }
    }

    if ($diff_start < 0) {
        $emit->('ERROR', 'patch contains no diff', $msg_loc, '');
        $stats->{errors} += $errors;
        $stats->{warnings} += $warnings;
        $stats->{checks} += $checks;
        return;
    }

    my $current_file = '';
    my $new_file = 0;
    my $binary = 0;
    my $new_lineno = 0;
    my $added_count = 0;
    my $has_spdx = 0;
    my $last_added = 0;
    my $finalize_ln = 1;

    my $finalize_file = sub {
        return if $current_file eq '';
        if ($new_file && !$binary && is_code_file($current_file) && !$has_spdx) {
            $emit->('ERROR', 'new file lacks SPDX-License-Identifier: GPL-2.0',
                    sprintf('#%d: FILE: %s:1:', $finalize_ln, $current_file), '');
        }
    };

    for my $j ($diff_start .. $#$lines) {
        my $line = $lines->[$j];

        if ($line =~ /^diff --git a\/(.+?) b\/(.+)$/) {
            $finalize_file->();
            $current_file = $2;
            $current_file =~ s/\s+$//;
            $new_file = 0;
            $binary = 0;
            $new_lineno = 0;
            $added_count = 0;
            $has_spdx = 0;
            $last_added = 0;
            $finalize_ln = $j + 1;
            next;
        }
        next if $current_file eq '';

        if ($line =~ /^new file mode /) {
            $new_file = 1;
            next;
        }
        if ($line =~ /^Binary files /) {
            $binary = 1;
            next;
        }
        if ($line =~ /^\+\+\+ \/dev\/null/) {
            next;
        }
        if ($line =~ /^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@/) {
            $new_lineno = $1;
            $last_added = 0;
            next;
        }
        if ($line =~ /^\\ No newline at end of file/) {
            if ($last_added) {
                $emit->('WARNING', 'file does not end with a newline',
                        sprintf('#%d: FILE: %s:%d:', $j + 1, $current_file, $new_lineno - 1), '');
            }
            $last_added = 0;
            next;
        }
        if ($line =~ /^\+(.*)$/ && $line !~ /^\+\+\+ /) {
            my $content = $1;
            $added_count++;
            if ($added_count <= 10 && $content =~ /SPDX-License-Identifier:/) {
                $has_spdx = 1;
            }
            $last_added = 1;
            my $loc = sprintf('#%d: FILE: %s:%d:', $j + 1, $current_file, $new_lineno);

            if ($content =~ /[ \t]+$/) {
                $emit->('ERROR', 'trailing whitespace', $loc, "+$content");
            }
            if ($content =~ /^(?:<{7}|={7}|>{7})(?:\s|$)/) {
                $emit->('ERROR', 'conflict marker in added line', $loc, "+$content");
            }
            my $len = expanded_length($content);
            if ($len > $max_line_length && is_code_file($current_file)) {
                $emit->('WARNING', "line over $max_line_length characters", $loc, "+$content");
            }
            if ($current_file =~ /\.(?:c|h|S|s)$/) {
                if ($content =~ /^ +(?!\*)/) {
                    $emit->('ERROR', 'code indent should use tabs where possible',
                            $loc, "+$content");
                } elsif ($strict && $content =~ /^\t+ +(?!\*)/) {
                    $emit->('WARNING', 'space after tab used for alignment', $loc, "+$content");
                }
            }
            $new_lineno++;
            next;
        }
        if ($line =~ /^ /) {
            $new_lineno++;
            $last_added = 0;
            next;
        }
        $last_added = 0;
    }
    $finalize_file->();

    $stats->{errors} += $errors;
    $stats->{warnings} += $warnings;
    $stats->{checks} += $checks;
}

sub check_input {
    my ($name) = @_;
    my $text = read_input($name);
    my $had_cr = 0;
    my @lines = split /\n/, $text, -1;
    pop @lines while @lines && $lines[-1] eq '';
    for my $line (@lines) {
        if ($line =~ s/\r$//) {
            $had_cr = 1;
        }
    }

    my @messages;
    my @current;
    for my $line (@lines) {
        if ($line =~ /^From [0-9a-f]{40} /) {
            push @messages, [ @current ] if @current;
            @current = ();
            next;
        }
        push @current, $line;
    }
    push @messages, [ @current ] if @current;
    @messages = (\@lines) if !@messages;

    my $stats = { errors => 0, warnings => 0, checks => 0, lines => 0 };
    if ($had_cr) {
        print "ERROR: DOS line endings\n#1: $name:\n\n";
        $stats->{errors}++;
    }
    $stats->{lines} += scalar(@lines);

    my $msg_no = 0;
    for my $msg (@messages) {
        $msg_no++;
        check_message($msg, $name, $msg_no, $stats);
    }

    my $failed = $stats->{errors} > 0 || ($strict && $stats->{warnings} > 0);
    my $summary = "total: $stats->{errors} errors, $stats->{warnings} warnings, "
        . "$stats->{checks} checks, $stats->{lines} lines checked\n";
    print $summary;
    if ($failed) {
        print "$name has style problems, please review.\n\n";
        return 1;
    }
    print "$name has no obvious style problems and is ready for submission.\n\n";
    return 0;
}

my $failed = 0;
for my $name (@inputs) {
    $failed += check_input($name);
}
exit($failed ? 1 : 0);
