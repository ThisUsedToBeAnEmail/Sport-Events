use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
my $pass = $se->issue_pass(at => 100, person => 3, zones => [ 1, 2 ]);
my $token = $pass->{token};
my $seq = 0;

sub scan { $se->scan(at => 200, scanner => 1, seq => ++$seq, gate => 1, token => $token, @_) }

sub answer {
    my ($got) = @_;
    return { map { $_ => $got->{$_} } qw(open reason duplicate pass) };
}

my $got = scan();
is_deeply(answer($got), { open => 1, reason => undef, duplicate => 0, pass => 1 }, 'a gate in the pass zones opens');
is($got->{ok}, 1, 'ok says the same as open');
is($got->{log_seq}, 3, 'the answer is logged');
is_deeply(answer(scan(gate => 2)), { open => 1, reason => undef, duplicate => 0, pass => 1 }, 'another gate in the pass zones opens');
is_deeply(answer(scan(gate => 3)), { open => 1, reason => undef, duplicate => 0, pass => 1 }, 'a gate at another venue in a zone of the pass opens');

$got = scan(gate => 4);
is_deeply(answer($got), { open => 0, reason => 'zone', duplicate => 0, pass => 1 }, 'a gate outside the pass zones is refused with zone');
is($got->{ok}, 0, 'ok is 0 for a refusal');
is_deeply(answer(scan(gate => 99)), { open => 0, reason => 'unknown_gate', duplicate => 0, pass => 1 }, 'a gate the data does not hold');

my ($head, $tag) = $token =~ /\A(.*\.)([0-9a-f]{64})\z/;
(my $bad_tag = $tag) =~ tr/0-9a-f/1-9a-f0/;
is_deeply(answer(scan(token => $head . substr($bad_tag, 0, 1) . substr($tag, 1))), { open => 0, reason => 'forged', duplicate => 0, pass => 0 },
    'one character of the tag changed is forged');
is_deeply(answer(scan(token => $head . substr($tag, 0, 63) . substr($bad_tag, 63))), { open => 0, reason => 'forged', duplicate => 0, pass => 0 },
    'the last character of the tag changed is forged');

(my $more_zones = $token) =~ s/\.0000000000000003\./.000000000000000b./ or die 'no zone set in the token';
is_deeply(answer(scan(gate => 4, token => $more_zones)), { open => 0, reason => 'forged', duplicate => 0, pass => 0 },
    'a zone bit added to a good token is forged');
(my $other_person = $token) =~ s/\ASE1\.1\.3\./SE1.1.4./ or die;
is_deeply(answer(scan(token => $other_person)), { open => 0, reason => 'forged', duplicate => 0, pass => 0 }, 'another person on a good token is forged');

for my $text ('', 'hello', 'SE1.1.3', uc $token, " $token", "$token ", $token . '0', 'SE1.01.3.' . substr($token, 8),
    'SE2' . substr($token, 3), "SE1.1.3.0000000000000003.$tag.$tag") {
    is(scan(token => $text)->{reason}, 'forged', 'a token not in the one form is forged: ' . (length $text > 24 ? substr($text, 0, 24) . '...' : "'$text'"));
}

my $elsewhere = Arden::open_run();
$elsewhere->issue_pass(at => 1, person => 1, zones => [1]) for 1 .. 4;
my $fifth = $elsewhere->issue_pass(at => 1, person => 3, zones => [ 1, 2 ]);
is_deeply(answer(scan(token => $fifth->{token})), { open => 0, reason => 'unknown_pass', duplicate => 0, pass => 0 },
    'a token signed with the key for a pass this run never issued is unknown_pass');
my $clash = Arden::open_run()->issue_pass(at => 1, person => 9, zones => [1]);
is_deeply(answer(scan(token => $clash->{token})), { open => 0, reason => 'forged', duplicate => 0, pass => 0 },
    'a token signed with the key whose pass id here belongs to another person is forged');

ok($se->cancel_pass(at => 43200, pass => 1)->{ok}, 'the pass is cancelled at noon');
is_deeply(answer(scan(at => 43201)), { open => 0, reason => 'cancelled', duplicate => 0, pass => 1 }, 'a scan one second later is refused with cancelled');
is_deeply(answer(scan(at => 43200)), { open => 0, reason => 'cancelled', duplicate => 0, pass => 1 }, 'so is one in the same second');
is_deeply(answer(scan(at => 43000)), { open => 0, reason => 'cancelled', duplicate => 0, pass => 1 },
    'and one that carries an earlier time, since it was scanned after the cancel');
is_deeply(answer(scan(at => 43201, gate => 4)), { open => 0, reason => 'cancelled', duplicate => 0, pass => 1 },
    'a cancelled pass at a gate outside its zones says cancelled');

is($se->last_seq, 3 + $seq, 'every answer is logged, and the cancel');
my $scans = $se->scans_for_pass(1);
is(scalar @$scans, 9, 'the pass lists the nine scans that named it');
is_deeply($scans->[0], { scanner => 1, seq => 1, gate => 1, pass => 1, open => 1, reason => undef, at => 200, log_seq => 3 }, 'a scan read back holds its answer');
is_deeply([ map { $_->{log_seq} } @$scans ], [ sort { $a <=> $b } map { $_->{log_seq} } @$scans ], 'in the order they were logged');
is(scalar @{ $se->scans }, $seq, 'and the run lists every scan');
is(scalar @{ $se->scans_for_pass(2) }, 0, 'a pass with no scans lists none');

eval { $se->scan(at => 1, scanner => 1, seq => 1, gate => 1) };
like($@, qr/scan needs token/, 'a scan with no token croaks');
eval { scan(token => []) };
like($@, qr/scan: token must be a string/, 'a token that is not a string croaks');
eval { scan(seq => -1) };
like($@, qr/scan: seq must be a whole number/, 'a sequence below nothing croaks');

done_testing;
