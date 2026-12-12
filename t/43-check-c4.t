use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use LogWriter;

my $dir = Arden::run_dir();
my $log = "$dir/log.bin";
my $head = LogWriter::header(data => $Arden::DATA);
my @good = (
    LogWriter::pass_issue(2, pass => 1, person => 3, zones => [ 1, 2 ]),
    LogWriter::scan(3, seq => 1, gate => 1, pass => 1, open => 1, at => 43000),
    LogWriter::pass_cancel(4, pass => 1, at => 43200),
);

sub verdict {
    LogWriter::write_log($log, $head, @_);
    my ($exit, $out, $err) = Arden::check($log, $Arden::DATA);
    my ($c4) = $out =~ /^(C4 .*)$/m;
    return ($exit, $c4, $out, $err);
}

my ($exit, $c4, $out) = verdict(@good, LogWriter::scan(5, seq => 2, gate => 1, pass => 1, open => 1, at => 43201));
is($exit, 1, 'a gate opened one second after the cancel fails the check');
is($c4, 'C4 FAIL seq 5: gate 1 opened for pass 1 at 43201, after its cancel at 43200 (seq 4)', 'and names the rule, the sequence and both times');
like($out, qr/^C3 ok$/m, 'C3 still holds');

($exit, $c4) = verdict(@good);
is($exit, 0,       'the same log with the one record taken out passes');
is($c4,   'C4 ok', 'and says so');

($exit, $c4) = verdict(@good, LogWriter::scan(5, seq => 2, gate => 1, pass => 1, open => 0, reason => 3, at => 43201));
is($exit, 0, 'the same scan refused as cancelled passes');

($exit, $c4) = verdict(@good, LogWriter::scan(5, seq => 2, gate => 1, pass => 1, open => 1, at => 43100));
is($exit, 1, 'a scan logged after the cancel with an earlier time still fails');
is($c4, 'C4 FAIL seq 5: gate 1 opened for pass 1 at 43100, after its cancel at 43200 (seq 4)', 'and is named');

($exit, $c4) = verdict(
    LogWriter::pass_issue(2, pass => 1, person => 3, zones => [ 1, 2 ]),
    LogWriter::scan(3, seq => 1, gate => 2, pass => 1, open => 1, at => 43201),
    LogWriter::pass_cancel(4, pass => 1, at => 43200));
is($exit, 1, 'a scan logged before the cancel with a later time fails');
is($c4, 'C4 FAIL seq 3: gate 2 opened for pass 1 at 43201, after its cancel at 43200 (seq 4)', 'and the line names the scan');

($exit, $c4) = verdict(
    LogWriter::pass_issue(2, pass => 1, person => 3, zones => [ 1, 2 ]),
    LogWriter::scan(3, seq => 1, gate => 2, pass => 1, open => 1, at => 43200),
    LogWriter::pass_cancel(4, pass => 1, at => 43200));
is($exit, 0, 'a scan logged before a cancel in the same second passes');

done_testing;
