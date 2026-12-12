use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $se = Arden::open_run();
my %base = (at => 100, session => 1, sport => 1, venue => 1, start => 36000, end => 43200, call => 34200);

sub try { $se->schedule(%base, @_) }

is_deeply(try(), { ok => 1, seq => 2, session => 1 }, 'a session is scheduled and logged');
my $seq = $se->last_seq;

is_deeply(try(session => 2, venue => 9), { ok => 0, reason => 'unknown_venue' }, 'a venue the data does not hold');
is_deeply(try(session => 2, sport => 9), { ok => 0, reason => 'unknown_sport' }, 'a sport the data does not hold');
is_deeply(try(venue => 2), { ok => 0, reason => 'session_exists', with => 1 }, 'a session id already used');

is_deeply(try(session => 2, venue => 2, start => 50000, end => 50000, call => 49000), { ok => 0, reason => 'times' },
    'a session that ends when it starts');
is_deeply(try(session => 2, venue => 2, start => 50000, end => 49999, call => 49000), { ok => 0, reason => 'times' },
    'a session that ends before it starts');
is_deeply(try(session => 2, venue => 2, start => 50000, end => 50001, call => 50000), { ok => 0, reason => 'call' },
    'a call time at the start');
is_deeply(try(session => 2, venue => 2, start => 50000, end => 50001, call => 50001), { ok => 0, reason => 'call' },
    'a call time after the start');
is($se->last_seq, $seq, 'a refusal is not logged');
ok(try(session => 2, venue => 2, start => 50000, end => 50001, call => 49999)->{ok},
    'a session one second long with its call one second before is accepted');

is_deeply(try(session => 3, start => 43199, end => 50000, call => 43000), { ok => 0, reason => 'overlap', with => 1 },
    'a start one second inside another session overlaps, and the refusal names it');
is_deeply(try(session => 3, start => 30000, end => 36001, call => 29000), { ok => 0, reason => 'overlap', with => 1 },
    'an end one second inside another session overlaps');
is_deeply(try(session => 3, start => 37000, end => 38000, call => 36500), { ok => 0, reason => 'overlap', with => 1 },
    'a session inside another overlaps');
is_deeply(try(session => 3, start => 30000, end => 50000, call => 29000), { ok => 0, reason => 'overlap', with => 1 },
    'a session around another overlaps');

is_deeply(try(session => 3, start => 43200, end => 50000, call => 43000), { ok => 0, reason => 'changeover', with => 1 },
    'a start as the other ends is inside the changeover');
is_deeply(try(session => 3, start => 43200 + 3599, end => 50000, call => 43000), { ok => 0, reason => 'changeover', with => 1 },
    'a start one second short of the changeover after another');
is_deeply(try(session => 3, start => 43200 + 3600, end => 50000, call => 43000), { ok => 1, seq => 4, session => 3 },
    'a session exactly the changeover after another is accepted');

is_deeply(try(session => 4, start => 30000, end => 36000 - 3599, call => 29000), { ok => 0, reason => 'changeover', with => 1 },
    'an end one second short of the changeover before another');
ok(try(session => 4, start => 30000, end => 36000 - 3600, call => 29000)->{ok},
    'a session that ends exactly the changeover before another is accepted');

ok(try(session => 5, venue => 3, call => 34000)->{ok}, 'another venue holds a session at the same time');
is_deeply(try(session => 6, venue => 3, start => 43200 + 1799, end => 50000, call => 43000),
    { ok => 0, reason => 'changeover', with => 5 }, 'each venue has its own changeover time');
ok(try(session => 6, venue => 3, start => 43200 + 1800, end => 50000, call => 43000)->{ok}, 'and it is the one in the data');

is_deeply([ map { $_->{id} } @{ $se->sessions } ], [ 1, 2, 3, 4, 5, 6 ], 'the sessions are read back in the order they were made');
is_deeply($se->sessions->[0], { id => 1, sport => 1, venue => 1, at => 100, start => 36000, end => 43200, call => 34200, seq => 2 },
    'a session read back holds what was scheduled');

my $small = Arden::open_run(data => Arden::copy_data('limits.txt' => sub { s/sessions=64/sessions=2/ or die }));
ok($small->schedule(%base)->{ok}, 'with room for two sessions the first is accepted');
ok($small->schedule(%base, session => 2, venue => 2)->{ok}, 'and the second');
is_deeply($small->schedule(%base, session => 3, venue => 3), { ok => 0, reason => 'full' }, 'the third is refused as full');

eval { $se->schedule(at => 1, session => 9) };
like($@, qr/schedule needs sport/, 'a missing name croaks');
eval { try(colour => 'red') };
like($@, qr/schedule does not take colour/, 'a name it does not take croaks');
eval { try(start => 'noon') };
like($@, qr/schedule: start must be a whole number/, 'a time that is not a number croaks');
eval { try(session => -1) };
like($@, qr/schedule: session must be a whole number from 0/, 'an id below nothing croaks');
eval { try(venue => 1.5) };
like($@, qr/schedule: venue must be a whole number/, 'half a venue croaks');
eval { $se->schedule(%base, 'odd') };
like($@, qr/schedule takes name => value pairs/, 'an odd list croaks');

done_testing;
