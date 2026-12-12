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
    LogWriter::scan(3, scanner => 7, seq => 41, gate => 1, pass => 1, open => 1, at => 100),
    LogWriter::scan(4, scanner => 8, seq => 41, gate => 1, pass => 1, open => 1, at => 101),
);

sub verdict {
    LogWriter::write_log($log, $head, @_);
    my ($exit, $out, $err) = Arden::check($log, $Arden::DATA);
    my ($c5) = $out =~ /^(C5 .*)$/m;
    return ($exit, $c5, $out, $err);
}

my ($exit, $c5, $out) = verdict(@good, LogWriter::scan(5, scanner => 7, seq => 41, gate => 1, pass => 1, open => 1, at => 102));
is($exit, 1, 'a scan counted twice fails the check');
is($c5, 'C5 FAIL seq 5: scanner 7 scan 41 was counted before, at seq 3', 'and names the rule, the sequence and where it was first counted');
like($out, qr/^C3 ok$/m, 'C3 still holds');
like($out, qr/^C4 ok$/m, 'C4 still holds');

($exit, $c5) = verdict(@good);
is($exit, 0,       'the same log with the one record taken out passes');
is($c5,   'C5 ok', 'and says so');

($exit, $c5) = verdict(@good, LogWriter::scan(5, scanner => 7, seq => 41, gate => 4, pass => 1, open => 0, reason => 4, at => 102));
is($exit, 1, 'a scan counted twice fails even when the second was refused');

($exit, $c5) = verdict(@good,
    LogWriter::scan(5, scanner => 9, seq => 1, gate => 1, pass => 0, open => 0, reason => 6, at => 102),
    LogWriter::scan(6, scanner => 9, seq => 1, gate => 1, pass => 0, open => 0, reason => 6, at => 103));
is($exit, 0, 'a scan refused as full was not counted, so sent again it is not a second count');

($exit, $c5) = verdict(@good, LogWriter::scan(5, scanner => 7, seq => 2**32 + 41, gate => 1, pass => 1, open => 1, at => 102));
is($exit, 0, 'the same low 32 bits of a sequence is another scan');

done_testing;
