use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use POSIX ();
use Sport::Events;

plan skip_all => 'stop points need a build with SE_TEST_HOOKS: SE_TEST_HOOKS=1 perl Makefile.PL' if !Sport::Events::_test_hooks();

Arden::watchdog(60);

my %point = (1 => 'after the append', 2 => 'after the dirty flag is set', 3 => 'after the change is applied');

for my $stop (1, 2, 3) {
    my $run = Arden::run_dir();
    my $se = Arden::open_run(run => $run);
    ok($se->issue_pass(at => 10, person => 1, zones => [1])->{ok}, "$point{$stop}: a pass before the fault");

    pipe my $reader, my $writer or die "pipe: $!";
    my $pid = fork;
    die "fork: $!" if !defined $pid;
    if (!$pid) {
        close $reader;
        my $own = Arden::open_run(run => $run);
        Sport::Events::_stop_at($stop, fileno $writer);
        $own->issue_pass(at => 20, person => 2, zones => [ 1, 2 ]);
        POSIX::_exit(7);
    }
    close $writer;
    my $reached = sysread $reader, my $byte, 1;
    is($reached, 1, "$point{$stop}: the child reaches the stop point holding the lock");
    kill 'KILL', $pid;
    waitpid $pid, 0;
    is($? & 127, 9, "$point{$stop}: the child is killed with KILL");

    my $dirty = unpack 'L', substr(Arden::slurp(Arden::region_path($run)), 12, 4);
    is($dirty, $stop == 1 ? 0 : 1, "$point{$stop}: the dirty flag is " . ($stop == 1 ? 'clear' : 'set'));

    my $next = $se->issue_pass(at => 30, person => 3, zones => [3]);
    ok($next->{ok}, "$point{$stop}: the parent's next change is taken");
    is($next->{pass}, 3, "$point{$stop}: it follows the pass the child had logged");
    is($next->{seq},  4, "$point{$stop}: with the next sequence");
    is_deeply([ map { $_->{person} } @{ $se->passes } ], [ 1, 2, 3 ], "$point{$stop}: the region holds all three passes");

    my $rebuilt = Arden::tables($se);
    $se->close;
    is(unpack('L', substr(Arden::slurp(Arden::region_path($run)), 12, 4)), 0, "$point{$stop}: the dirty flag is clear afterwards");
    unlink Arden::region_path($run) or die $!;
    my $fresh = Arden::open_run(run => $run);
    is_deeply(Arden::tables($fresh), $rebuilt, "$point{$stop}: the region matches a replay from nothing");
}

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
$se->issue_pass(at => 10, person => 1, zones => [1]);
pipe my $reader, my $writer or die "pipe: $!";
my $pid = fork;
die "fork: $!" if !defined $pid;
if (!$pid) {
    close $reader;
    my $own = Arden::open_run(run => $run);
    Sport::Events::_stop_at(2, fileno $writer);
    $own->issue_pass(at => 20, person => 2, zones => [2]);
    POSIX::_exit(7);
}
close $writer;
sysread $reader, my $byte, 1;
kill 'KILL', $pid;
waitpid $pid, 0;
is_deeply([ map { $_->{person} } @{ $se->passes } ], [ 1, 2 ], 'a read that finds the dirty flag set rebuilds the region first');
is($se->last_seq, 3, 'and gives the last sequence in the log');

done_testing;
