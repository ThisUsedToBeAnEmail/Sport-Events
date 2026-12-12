use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);

my $first = $se->issue_pass(at => 500, person => 3, zones => [ 1, 2 ]);
is($first->{ok},   1, 'a pass is issued');
is($first->{pass}, 1, 'the first pass is pass 1');
is($first->{seq},  2, 'and is the second record of the log');
like($first->{token}, qr/\ASE1\.1\.3\.0000000000000003\.[0-9a-f]{64}\z/, 'the token holds the pass, the person, the zone set and a tag');

my $second = $se->issue_pass(at => 501, person => 21, zones => [ 6, 3, 3 ]);
is($second->{pass}, 2, 'the next pass is pass 2');
like($second->{token}, qr/\ASE1\.2\.21\.0000000000000024\./, 'zones given in any order and twice make one set');
isnt(substr($second->{token}, -64), substr($first->{token}, -64), 'each pass has its own tag');

is_deeply($se->issue_pass(at => 502, person => 99, zones => [1]), { ok => 0, reason => 'unknown_person' }, 'a person the data does not hold');
is_deeply($se->issue_pass(at => 502, person => 3, zones => []), { ok => 0, reason => 'no_zones' }, 'a pass with no zones');
is_deeply($se->issue_pass(at => 502, person => 3, zones => [ 1, 7 ]), { ok => 0, reason => 'unknown_zone', zone => 7 },
    'a zone the data does not hold, named');
is($se->last_seq, 3, 'a refusal is not logged');

is_deeply($se->pass(1), {
    id => 1, person => 3, zones => [ 1, 2 ], issued_at => 500, cancelled => 0, cancelled_at => undef,
    token => $first->{token}, seq => 2,
}, 'a pass read back holds what was issued');
is($se->pass(3), undef, 'a pass that was never issued is undef');
is_deeply([ map { $_->{id} } @{ $se->person(3)->{passes} } ], [1], 'a person lists their passes');

is_deeply($se->cancel_pass(at => 600, pass => 1), { ok => 1, seq => 4, pass => 1 }, 'a pass is cancelled and logged');
is_deeply($se->cancel_pass(at => 601, pass => 1), { ok => 0, reason => 'already_cancelled' }, 'a pass cancelled twice is refused');
is_deeply($se->cancel_pass(at => 601, pass => 9), { ok => 0, reason => 'unknown_pass' }, 'a pass that was never issued cannot be cancelled');
is($se->last_seq, 4, 'neither refusal is logged');
is($se->pass(1)->{cancelled},    1,   'the pass reads as cancelled');
is($se->pass(1)->{cancelled_at}, 600, 'with the time of the cancel');
is($se->pass(2)->{cancelled},    0,   'and the other pass does not');

my $before = Arden::tables($se);
$se->close;
unlink Arden::region_path($run) or die $!;
$se = Arden::open_run(run => $run);
is($se->pass(1)->{token}, $first->{token},  'the token for pass 1 is the same text after the log is replayed');
is($se->pass(2)->{token}, $second->{token}, 'and the token for pass 2');
is_deeply(Arden::tables($se), $before, 'the replay gives the same passes, cancel and all');

my $other_key = Arden::open_run(key => 'another-key-another-key-another-key-0000');
my $theirs = $other_key->issue_pass(at => 500, person => 3, zones => [ 1, 2 ]);
is(substr($theirs->{token}, 0, -64), substr($first->{token}, 0, -64), 'another key gives the same pass the same fields');
isnt($theirs->{token}, $first->{token}, 'and another tag');

my $small = Arden::open_run(data => Arden::copy_data('limits.txt' => sub { s/passes=256/passes=2/ or die }));
ok($small->issue_pass(at => 1, person => 1, zones => [1])->{ok}, 'with room for two passes the first is issued');
ok($small->issue_pass(at => 2, person => 2, zones => [1])->{ok}, 'and the second');
is_deeply($small->issue_pass(at => 3, person => 3, zones => [1]), { ok => 0, reason => 'full' }, 'the third is refused as full');

eval { $se->issue_pass(at => 1, person => 1, zones => 3) };
like($@, qr/issue_pass: zones must be an array of zone ids/, 'zones that are not an array croak');
eval { $se->issue_pass(at => 1, person => 1, zones => [65]) };
like($@, qr/issue_pass: a zone must be a whole number from 1 to 64/, 'a zone past 64 croaks');
eval { $se->issue_pass(at => 1, person => 1, zones => [0]) };
like($@, qr/issue_pass: a zone must be a whole number from 1 to 64/, 'zone 0 croaks');
eval { $se->cancel_pass(at => 1) };
like($@, qr/cancel_pass needs pass/, 'a cancel with no pass croaks');

done_testing;
