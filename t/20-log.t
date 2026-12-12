use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use LogWriter;
use Sport::Events;

if (!Sport::Events::_test_hooks()) {
    my $plain = Arden::open_run();
    is_deeply($plain->_mark('a mark'), { ok => 0, reason => 'test_hooks' }, 'a test mark is refused by a build without SE_TEST_HOOKS');
    is($plain->last_seq, 1, 'and nothing is logged');
    eval { Sport::Events::_stop_at(1, 2) };
    like($@, qr/built without SE_TEST_HOOKS/, 'a stop point croaks');
    eval { $plain->_region_mark(1) };
    like($@, qr/built without SE_TEST_HOOKS/, 'a region mark croaks');
    my $marked = Arden::run_dir();
    LogWriter::write_log(Arden::log_path($marked), LogWriter::header(data => $Arden::DATA), LogWriter::record(255, 2, 'a mark'));
    eval { Arden::open_run(run => $marked) };
    like($@, qr/log\.bin: record 2 is a test mark/, 'and a log that holds a test mark is refused');
    diag('the thousand marks run in a build made with SE_TEST_HOOKS=1 perl Makefile.PL');
    done_testing;
    exit;
}

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);

my $in_order = 1;
for my $n (1 .. 1000) {
    my $got = $se->_mark("mark $n");
    $in_order = 0 if !$got->{ok} || $got->{seq} != $n + 1;
}
ok($in_order, 'a thousand marks are appended, each with the next sequence');
is($se->_marks, 1000, 'the region counted a thousand');
is($se->last_seq, 1001, 'the last sequence is the header and a thousand');
$se->close;

my @records = LogWriter::read_log(Arden::log_path($run));
is(scalar @records, 1001, 'the log holds 1001 records');
is($records[0]{kind}, 1, 'the first is the header');
is(substr($records[0]{body}, 0, 8), 'SEVLOG01', 'with the log magic');
is(substr($records[0]{body}, 16, 32), LogWriter::data_digest($Arden::DATA), 'and the digest of the data');
is(scalar(grep { !$_->{crc_ok} } @records), 0, 'every record passes its checksum');
is_deeply([ map { $_->{seq} } @records ], [ 1 .. 1001 ], 'the sequences run from 1 by one');
is_deeply([ map { $_->{body} } @records[ 1 .. 1000 ] ], [ map { "mark $_" } 1 .. 1000 ], 'the marks are in the order they were made');
is(-s Arden::log_path($run), 88 + 24 * 1000 + length(join '', map { "mark $_" } 1 .. 1000), 'the log is the size of its records');

unlink Arden::region_path($run) or die $!;
$se = Arden::open_run(run => $run);
is($se->_marks, 1000, 'the log reopened with no region replays a thousand marks');
is($se->last_seq, 1001, 'and ends at the same sequence');
is($se->_mark('one more')->{seq}, 1002, 'the next mark carries on');

done_testing;
