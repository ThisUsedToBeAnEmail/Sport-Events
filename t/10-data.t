use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $se = Arden::open_run();

is_deeply($se->city, { name => 'Arden', day0 => '2027-07-20', tz => '+0100' }, 'the city');
is(scalar @{ $se->zones },  6, 'six zones');
is(scalar @{ $se->venues }, 3, 'three venues');
is(scalar @{ $se->gates },  4, 'four gates');
is(scalar @{ $se->sports }, 1, 'one sport');
is(scalar @{ $se->events }, 4, 'four events');
my $people = $se->people;
is(scalar @$people, 26, 'twenty-six people');
is(scalar(grep { $_->{role} eq 'athlete' } @$people),  20, 'twenty athletes');
is(scalar(grep { $_->{role} eq 'official' } @$people), 6,  'six officials');
is_deeply($se->limits, { sessions => 64, passes => 256, scans => 4096 }, 'the limits');

is_deeply($se->venues->[0], { id => 1, name => 'Arden-Stadium', changeover => 3600, capacity => 40000, x => 420, y => 310 },
    'a venue with every key');
is_deeply($se->gates->[3], { id => 4, venue => 3, zone => 4, name => 'training-warm-up' }, 'a gate links a venue and a zone');
is_deeply($se->zones->[0], { id => 1, name => 'field-of-play' }, 'a zone');
is_deeply($se->events->[2], { id => 3, sport => 1, name => 'long-jump' }, 'an event');
is_deeply($se->person(1), { id => 1, name => 'Ada-Okoro', role => 'athlete', sport => 1, passes => [] }, 'an athlete');
is_deeply($se->person(21), { id => 21, name => 'Uma-Castell', role => 'official', sport => undef, passes => [] }, 'an official');
is($se->person(27), undef, 'a person the data does not hold is undef');
is($se->last_seq, 1, 'a new run holds the header record');

my @bad = (
    [ 'an unknown kind', 'city.txt', sub { s/^zone id=1 /zoon id=1 /m }, qr/city\.txt line 4: unknown kind zoon/ ],
    [ 'a missing key', 'city.txt', sub { s/ changeover=3600//m }, qr/city\.txt line 11: venue: missing key changeover/ ],
    [ 'a gate on a venue that is not there', 'city.txt', sub { s/^gate id=4 venue=3/gate id=4 venue=9/m },
        qr/city\.txt line 18: gate: venue 9 is not defined/ ],
    [ 'a gate on a zone that is not there', 'city.txt', sub { s/^(gate id=4 venue=3) zone=4/$1 zone=7/m },
        qr/city\.txt line 18: gate: zone 7 is not defined/ ],
    [ 'a zone id past 64', 'city.txt', sub { s/^zone id=6 /zone id=65 /m }, qr/city\.txt line 9: zone: id 65 is past 64/ ],
    [ 'two venues of one id', 'city.txt', sub { s/^venue id=2 /venue id=1 /m },
        qr/city\.txt line 12: venue: id 1 is already defined on line 11/ ],
    [ 'an unknown key', 'city.txt', sub { s/^(zone id=2 name=\S+)/$1 colour=red/m }, qr/city\.txt line 5: zone: unknown key colour/ ],
    [ 'two spaces together', 'city.txt', sub { s/^zone id=3 /zone  id=3 /m }, qr/city\.txt line 6: zone: two spaces together/ ],
    [ 'a key with no value', 'city.txt', sub { s/^zone id=3 name=\S+/zone id=3 name=/m }, qr/city\.txt line 6: zone: key name has no value/ ],
    [ 'a field that is not key=value', 'city.txt', sub { s/^zone id=3 /zone 3 /m }, qr/city\.txt line 6: zone: '3' is not key=value/ ],
    [ 'a key given twice', 'city.txt', sub { s/^zone id=3 /zone id=3 id=3 /m }, qr/city\.txt line 6: zone: key id is given twice/ ],
    [ 'a number that is not one', 'city.txt', sub { s/capacity=6000/capacity=6e3/ }, qr/city\.txt line 12: venue: capacity 6e3 is not a whole number/ ],
    [ 'a carriage return', 'city.txt', sub { s/^(zone id=4 name=warm-up)$/$1\r/m }, qr/city\.txt line 7: a control character, byte 13/ ],
    [ 'a name too long', 'city.txt', sub { s/name=Arden-Pool/'name=' . ('p' x 48)/e }, qr/city\.txt line 12: venue: name is longer than 47 bytes/ ],
    [ 'a second city', 'city.txt', sub { s/^(city .*)$/$1\n$1/m }, qr/city\.txt line 3: city: a second city/ ],
    [ 'a day0 that is not a date', 'city.txt', sub { s/day0=2027-07-20/day0=20270720/ }, qr/city\.txt line 2: city: day0 20270720 is not a date/ ],
    [ 'no city', 'city.txt', sub { s/^city .*\n//m }, qr/city\.txt: no city line/ ],
    [ 'a kind in the wrong file', 'sport.txt', sub { $_ .= "zone id=7 name=extra\n" }, qr/sport\.txt line 6: unknown kind zone/ ],
    [ 'an event of a sport that is not there', 'sport.txt', sub { s/^event id=4 sport=1/event id=4 sport=2/m },
        qr/sport\.txt line 5: event: sport 2 is not defined/ ],
    [ 'an athlete with no sport', 'people.txt', sub { s/^(person id=2 .*) sport=1$/$1/m }, qr/people\.txt line 3: person: missing key sport/ ],
    [ 'a role the skeleton does not have', 'people.txt', sub { s/^(person id=22 .*)role=official/$1role=journalist/m },
        qr/people\.txt line 25: person: role journalist is not athlete or official/ ],
    [ 'two people of one id', 'people.txt', sub { s/^person id=26 /person id=25 /m }, qr/people\.txt line 29: person: id 25 is already defined on line 28/ ],
    [ 'a limit of nothing', 'limits.txt', sub { s/scans=4096/scans=0/ }, qr/limits\.txt line 2: limits: scans 0 is below 1/ ],
    [ 'no limits', 'limits.txt', sub { $_ = "-- nothing\n" }, qr/limits\.txt: no limits line/ ],
    [ 'a file that is not there', 'people.txt', sub { $_ = undef }, qr/people\.txt: cannot read / ],
);

for my $case (@bad) {
    my ($name, $file, $edit, $want) = @$case;
    my $data = Arden::copy_data($file => $edit);
    my $got = eval { Arden::open_run(data => $data) };
    is($got, undef, "$name is refused");
    like($@, $want, "$name: the reason names the file, the line and the key");
}

my $shuffled = Arden::copy_data('city.txt' => sub {
    s/^(venue id=1 .*)\n(venue id=2 .*)\n(venue id=3 .*)\n/$3\n$1\n$2\n/m or die 'no venues to move';
});
my $other = Arden::open_run(data => $shuffled);
is_deeply([ map { $_->{id} } @{ $other->venues } ], [ 1, 2, 3 ], 'venues defined out of order are read in order of id');

eval { Sport::Events->open(run => Arden::run_dir(), data => $Arden::DATA) };
like($@, qr/open needs key/, 'open croaks without a key');
eval { Sport::Events->open(run => Arden::run_dir(), data => $Arden::DATA, key => 'short') };
like($@, qr/the key must be at least 32 bytes/, 'a key under 32 bytes is refused');
eval { Sport::Events->open(run => '/no/such/run/dir', data => $Arden::DATA, key => $Arden::KEY) };
like($@, qr/the run directory .* is not there/, 'a run directory that is not there is refused');
eval { Sport::Events->open(run => Arden::run_dir(), data => $Arden::DATA, key => $Arden::KEY, colour => 'red') };
like($@, qr/open does not take colour/, 'open croaks on a name it does not take');

done_testing;
