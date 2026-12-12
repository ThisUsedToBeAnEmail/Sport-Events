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
    LogWriter::pass_issue(2, pass => 9, person => 3, zones => [ 1, 2 ]),
    LogWriter::scan(3, seq => 1, gate => 1, pass => 9, open => 1, at => 100),
    LogWriter::scan(4, seq => 2, gate => 4, pass => 9, open => 0, reason => 4, at => 101),
);

sub verdict {
    LogWriter::write_log($log, $head, @_);
    my ($exit, $out, $err) = Arden::check($log, $Arden::DATA);
    my ($c3) = $out =~ /^(C3 .*)$/m;
    return ($exit, $c3, $out, $err);
}

my ($exit, $c3, $out) = verdict(@good, LogWriter::scan(5, seq => 3, gate => 4, pass => 9, open => 1, at => 102));
is($exit, 1, 'a gate opened for a pass outside its zones fails the check');
is($c3, 'C3 FAIL seq 5: gate 4 in zone 4 opened for pass 9, whose zones are 1 2', 'and names the rule, the sequence, the gate and the zones');
like($out, qr/^C1 ok$/m, 'C1 still holds');
like($out, qr/^C4 ok$/m, 'C4 still holds');
like($out, qr/^C5 ok$/m, 'C5 still holds');

($exit, $c3) = verdict(@good);
is($exit, 0,       'the same log with the one record taken out passes');
is($c3,   'C3 ok', 'and says so');

($exit, $c3) = verdict(@good, LogWriter::scan(5, seq => 3, gate => 2, pass => 77, open => 1, at => 102));
is($exit, 1, 'a gate opened for a pass that was never issued fails');
is($c3, 'C3 FAIL seq 5: gate 2 opened for pass 77, which was never issued', 'and is named');

($exit, $c3) = verdict(@good, LogWriter::scan(5, seq => 3, gate => 99, pass => 9, open => 1, at => 102));
is($exit, 1, 'a gate the data does not hold, opened, fails');
is($c3, 'C3 FAIL seq 5: gate 99 opened for pass 9, and the data does not define that gate', 'and is named');

($exit, $c3) = verdict(@good, LogWriter::scan(5, seq => 3, gate => 4, pass => 9, open => 0, reason => 4, at => 102));
is($exit, 0, 'the same scan refused passes');

done_testing;
