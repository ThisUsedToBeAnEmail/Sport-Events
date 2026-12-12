use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use LogWriter;
use Sport::Events;

sub answer {
    my ($got) = @_;
    return { map { $_ => $got->{$_} } qw(open reason pass at log_seq) };
}

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
my $token = $se->issue_pass(at => 100, person => 3, zones => [ 1, 2 ])->{token};
my %scan = (at => 200, scanner => 7, seq => 41, gate => 1, token => $token);

my $first = $se->scan(%scan);
is($first->{duplicate}, 0, 'the first time a scan is seen it is not a duplicate');
is($first->{open}, 1, 'and it opens');
my $second = $se->scan(%scan);
my $third = $se->scan(%scan, at => 999);
is($second->{duplicate}, 1, 'the second time it is');
is($third->{duplicate},  1, 'and the third');
is_deeply(answer($second), answer($first), 'the second gets the first answer');
is_deeply(answer($third),  answer($first), 'the third gets the first answer, with the time of the first');
is($se->last_seq, 3, 'one scan sent three times is logged once');

my $refused = $se->scan(%scan, seq => 42, gate => 4);
is($refused->{reason}, 'zone', 'a refused scan');
my $again = $se->scan(%scan, seq => 42, gate => 1);
is($again->{duplicate}, 1, 'sent again at a gate that would open is a duplicate');
is_deeply(answer($again), answer($refused), 'and keeps its first answer');

my $other = $se->scan(%scan, scanner => 8);
is($other->{duplicate}, 0, 'the same sequence from another scanner is a new scan');
is($other->{log_seq}, 5, 'and is logged');

my $big = $se->scan(%scan, seq => 2**32 + 41);
is($big->{duplicate}, 0, 'a sequence past 32 bits is its own scan');
is($se->scan(%scan, seq => 2**32 + 41)->{duplicate}, 1, 'and is known the second time');

$se->close;
my @kinds = map { $_->{kind} } LogWriter::read_log(Arden::log_path($run));
is(scalar(grep { $_ == 5 } @kinds), 4, 'four scans were logged for nine sent');

unlink Arden::region_path($run) or die $!;
$se = Arden::open_run(run => $run);
my $after = $se->scan(%scan);
is($after->{duplicate}, 1, 'after a replay the scan is still known');
is_deeply(answer($after), answer($first), 'and still gets its first answer');

my $small = Arden::open_run(data => Arden::copy_data('limits.txt' => sub { s/scans=4096/scans=2/ or die }));
my $pass = $small->issue_pass(at => 1, person => 1, zones => [1])->{token};
my %tiny = (at => 2, scanner => 1, gate => 1, token => $pass);
ok($small->scan(%tiny, seq => 1)->{open}, 'with room for two scans the first opens');
ok($small->scan(%tiny, seq => 2)->{open}, 'and the second');
my $full = $small->scan(%tiny, seq => 3);
is_deeply([ @$full{qw(open reason duplicate)} ], [ 0, 'full', 0 ], 'the third is refused as full');
is($small->last_seq, 5, 'the refusal is logged');
is($small->scan(%tiny, seq => 1)->{duplicate}, 1, 'a scan already held is still answered as a duplicate');
is(scalar @{ $small->scans }, 2, 'and the table holds the two it has room for');

done_testing;
