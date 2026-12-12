use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
Arden::mixed($se, 150);
my $live = Arden::tables($se);

cmp_ok($live->{last_seq}, '>=', 101, "a hundred changes and more are in the log ($live->{last_seq} records)");
cmp_ok(scalar @{ $live->{sessions} }, '>=', 5,  'sessions among them');
cmp_ok(scalar @{ $live->{passes} },   '>=', 10, 'passes among them');
cmp_ok(scalar @{ $live->{scans} },    '>=', 30, 'scans among them');
cmp_ok(scalar(grep { $_->{cancelled} } @{ $live->{passes} }), '>=', 1, 'a cancelled pass among them');
cmp_ok(scalar(grep { !$_->{open} } @{ $live->{scans} }), '>=', 1, 'a refused scan among them');
$se->close;

unlink Arden::region_path($run) or die $!;
$se = Arden::open_run(run => $run);
my $replayed = Arden::tables($se);
is($replayed->{last_seq}, $live->{last_seq}, 'the region thrown away and the log replayed: the same last sequence');
is_deeply($replayed->{$_}, $live->{$_}, "the same $_") for qw(sessions passes scans);
$se->close;

$se = Arden::open_run(run => $run);
is_deeply(Arden::tables($se), $live, 'the run closed and opened again reads the same');

done_testing;
