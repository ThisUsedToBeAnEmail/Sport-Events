package Arden;

use strict;
use warnings;
use File::Basename ();
use File::Spec ();
use File::Temp ();

our ($ROOT, $DATA, $KEY, $CHECK);

BEGIN {
    $ROOT  = File::Basename::dirname(File::Basename::dirname(File::Basename::dirname(File::Spec->rel2abs(__FILE__))));
    $DATA  = File::Spec->catdir($ROOT, 't', 'data', 'arden');
    $KEY   = 'arden-test-key-abcdefghijklmnopqrstuvwxyz-abcdefghijklmnop';
    $CHECK = File::Spec->catfile($ROOT, 'bin', 'sport-events-check');
}

sub watchdog {
    my ($seconds) = @_;
    $SIG{ALRM} = 'DEFAULT';
    alarm($seconds || 60);
    return;
}

sub run_dir {
    return File::Temp::tempdir('se-run-XXXXXX', TMPDIR => 1, CLEANUP => 1);
}

sub open_run {
    my (%o) = @_;
    return Sport::Events->open(run => $o{run} // run_dir(), data => $o{data} // $DATA, key => $o{key} // $KEY);
}

sub slurp {
    my ($path) = @_;
    open my $fh, '<:raw', $path or die "cannot read $path: $!";
    local $/;
    my $bytes = <$fh>;
    close $fh;
    return $bytes;
}

sub spew {
    my ($path, $bytes) = @_;
    open my $fh, '>:raw', $path or die "cannot write $path: $!";
    print {$fh} $bytes;
    close $fh or die "cannot write $path: $!";
    return;
}

sub log_path    { File::Spec->catfile($_[0], 'log.bin') }
sub region_path { File::Spec->catfile($_[0], 'region.bin') }

sub copy_data {
    my (%edit) = @_;
    my $dir = File::Temp::tempdir('se-data-XXXXXX', TMPDIR => 1, CLEANUP => 1);
    for my $name (qw(city.txt sport.txt people.txt limits.txt)) {
        my $text = slurp(File::Spec->catfile($DATA, $name));
        if (my $change = $edit{$name}) {
            local $_ = $text;
            $change->();
            $text = $_;
        }
        next if !defined $text;
        spew(File::Spec->catfile($dir, $name), $text);
    }
    return $dir;
}

sub mixed {
    my ($se, $count) = @_;
    my $x = 7;
    my $next = sub { $x = ($x * 75 + 74) % 65537; return $x % $_[0] };
    my ($at, $session, $scan) = (30000, 0, 0);
    my @tokens;
    for my $i (1 .. $count) {
        $at += 1 + $next->(40);
        my $pick = $next->(10);
        if ($pick == 0) {
            $session++;
            my $start = 36000 + 7200 * $next->(12);
            $se->schedule(at => $at, session => $session, sport => 1, venue => 1 + $next->(3),
                start => $start, end => $start + 3600, call => $start - 1800);
        }
        elsif ($pick <= 2 || !@tokens) {
            my %zones = map { 1 + $next->(6) => 1 } 1 .. 1 + $next->(3);
            my $got = $se->issue_pass(at => $at, person => 1 + $next->(26), zones => [ sort { $a <=> $b } keys %zones ]);
            push @tokens, $got->{token};
        }
        elsif ($pick == 3) {
            $se->cancel_pass(at => $at, pass => 1 + $next->(scalar @tokens));
        }
        else {
            my $repeat = $scan && $next->(8) == 0;
            $scan++ if !$repeat;
            $se->scan(at => $at, scanner => 1 + ($scan % 3), seq => $scan, gate => 1 + $next->(5),
                token => $tokens[ $next->(scalar @tokens) ]);
        }
    }
    return;
}

sub tables {
    my ($se) = @_;
    return {
        last_seq => $se->last_seq,
        sessions => $se->sessions,
        passes   => $se->passes,
        scans    => $se->scans,
    };
}

sub check {
    my ($log, $data) = @_;
    my $err_file = File::Temp->new(TEMPLATE => 'se-check-XXXXXX', TMPDIR => 1);
    open my $keep, '>&', \*STDERR or die "cannot keep STDERR: $!";
    open STDERR, '>', $err_file->filename or die "cannot send STDERR to a file: $!";
    my $pid = open my $out, '-|', $CHECK, $log, $data;
    my $text = '';
    if ($pid) {
        local $/;
        $text = <$out> // '';
        close $out;
    }
    my $status = $?;
    open STDERR, '>&', $keep or die "cannot bring STDERR back: $!";
    die "cannot run $CHECK" if !$pid;
    return ($status >> 8, $text, slurp($err_file->filename), $status & 127);
}

1;
