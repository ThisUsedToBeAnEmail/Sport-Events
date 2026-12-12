use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use POSIX ();
use Sport::Events;

Arden::watchdog(60);

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);

sub child {
    my ($code) = @_;
    my $pid = fork;
    die "fork: $!" if !defined $pid;
    if (!$pid) {
        my $ok = eval { $code->(); 1 };
        POSIX::_exit($ok ? 0 : 1);
    }
    return $pid;
}

sub reap {
    my ($pid) = @_;
    waitpid $pid, 0;
    return $?;
}

is(reap(child(sub { $se->issue_pass(at => 100, person => 3, zones => [ 1, 2 ])->{ok} or die })), 0,
    'a child changes the run through the handle it was forked with');
is_deeply([ map { $_->{person} } @{ $se->passes } ], [3], 'the parent reads the pass the child issued');

is(reap(child(sub {
    my $own = Arden::open_run(run => $run);
    $own->issue_pass(at => 101, person => 4, zones => [2])->{ok} or die;
})), 0, 'a child opens the run after the fork and changes it');
is_deeply([ map { $_->{person} } @{ $se->passes } ], [ 3, 4 ], 'the parent reads that pass too');
is($se->last_seq, 3, 'and the sequence both wrote to');

my @children = map {
    my $person = $_;
    child(sub {
        my $own = Arden::open_run(run => $run);
        for my $n (1 .. 25) {
            $own->issue_pass(at => 200 + $n, person => $person, zones => [1])->{ok} or die;
        }
    });
} 5, 6;
is(reap($_), 0, 'a child that issues twenty-five passes beside another ends well') for @children;
my $passes = $se->passes;
is(scalar @$passes, 52, 'every pass of both children is in the region');
is_deeply([ map { $_->{id} } @$passes ], [ 1 .. 52 ], 'with ids that run on by one');
is_deeply([ sort { $a <=> $b } map { $_->{seq} } @$passes ], [ 2 .. 53 ], 'and sequences that run on by one');
is(scalar(grep { $_->{person} == 5 } @$passes), 25, 'twenty-five from the first child');
is(scalar(grep { $_->{person} == 6 } @$passes), 25, 'twenty-five from the second');

SKIP: {
    skip 'the region mark needs a build with SE_TEST_HOOKS', 2 if !Sport::Events::_test_hooks();
    is(reap(child(sub { my $own = Arden::open_run(run => $run); $own->_region_mark(4242) })), 0,
        'a child writes a test mark into the region');
    is($se->_region_mark, 4242, 'the parent reads it');
}

done_testing;
