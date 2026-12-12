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
    LogWriter::session_add(2, session => 6, venue => 2, start => 36000, end => 39600),
    LogWriter::session_add(3, session => 8, venue => 1, start => 36000, end => 39600),
);

sub verdict {
    LogWriter::write_log($log, $head, @_);
    my ($exit, $out, $err) = Arden::check($log, $Arden::DATA);
    my ($c1) = $out =~ /^(C1 .*)$/m;
    return ($exit, $c1, $out, $err);
}

my ($exit, $c1, $out) = verdict(@good, LogWriter::session_add(4, session => 7, venue => 2, start => 39600 + 1800, end => 50000));
is($exit, 1, 'a session inside the changeover fails the check');
is($c1, 'C1 FAIL seq 4: venue 2 session 7 starts 1800 s after session 6 ends, changeover 2700 s', 'and names the rule, the sequence and the sessions');
like($out, qr/^C3 ok$/m, 'the other rules still hold');

($exit, $c1) = verdict(@good);
is($exit, 0,       'the same log with the one record taken out passes');
is($c1,   'C1 ok', 'and says so');

($exit, $c1) = verdict(@good, LogWriter::session_add(4, session => 7, venue => 2, start => 39600 + 2700, end => 50000));
is($exit, 0, 'a session exactly the changeover after another passes');

($exit, $c1) = verdict(@good, LogWriter::session_add(4, session => 7, venue => 2, start => 39599, end => 50000));
is($exit, 1, 'two sessions at once fail the check');
is($c1, 'C1 FAIL seq 4: venue 2 session 7 (39599 to 50000) overlaps session 6 (36000 to 39600)', 'and are named');

($exit, $c1) = verdict(@good, LogWriter::session_add(4, session => 7, venue => 2, start => 30000, end => 36000 - 2699));
is($exit, 1, 'a session that ends inside the changeover before another fails');
is($c1, 'C1 FAIL seq 4: venue 2 session 7 ends 2699 s before session 6 starts, changeover 2700 s', 'and is named');

($exit, $c1) = verdict(@good, LogWriter::session_add(4, session => 7, venue => 9, start => 1, end => 2));
is($exit, 1, 'a session at a venue the data does not hold fails');
like($c1, qr/^C1 FAIL seq 4: session 7 is at venue 9, which the data does not define$/, 'and is named');

($exit, $c1) = verdict(@good,
    LogWriter::session_add(4, session => 7, venue => 2, start => 39601, end => 39700),
    LogWriter::session_add(5, session => 9, venue => 1, start => 39601, end => 39700));
is($exit, 1, 'two breaks fail');
like($c1, qr/^C1 FAIL seq 4: .* \(and 1 more\)$/, 'the line names the first and counts the rest');

done_testing;
