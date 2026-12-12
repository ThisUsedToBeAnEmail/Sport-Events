use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use LogWriter;
use Sport::Events;

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
$se->issue_pass(at => 10 * $_, person => $_, zones => [ 1, $_ ]) for 1 .. 3;
$se->close;

my $log = Arden::slurp(Arden::log_path($run));
my @records = LogWriter::read_log(Arden::log_path($run));
is(scalar @records, 4, 'a header and three passes');
my $last = $records[-1];
is($last->{offset} + $last->{size}, length $log, 'the last record ends the log');

my ($opened, $cut, $kept, $carried) = (0, 0, 0, 0);
for my $at ($last->{offset} + 1 .. length($log) - 1) {
    my $copy = Arden::run_dir();
    Arden::spew(Arden::log_path($copy), substr($log, 0, $at));
    my $again = eval { Arden::open_run(run => $copy) } or do { diag("cut at $at: $@"); next };
    $opened++;
    $cut++ if -s Arden::log_path($copy) == $last->{offset};
    $kept++ if $again->last_seq == 3 && @{ $again->passes } == 2;
    my $next = $again->issue_pass(at => 99, person => 9, zones => [1]);
    $carried++ if $next->{ok} && $next->{pass} == 3 && $next->{seq} == 4;
}
my $cuts = $last->{size} - 1;
is($opened,  $cuts, "the log cut at each of the $cuts offsets inside its last record opens");
is($cut,     $cuts, 'each open cuts the torn record off');
is($kept,    $cuts, 'each replays the records before it');
is($carried, $cuts, 'and each takes the next change with the sequence the torn record had');

my $copy = Arden::run_dir();
my $bad_sum = $log;
substr($bad_sum, -1, 1) = chr(ord(substr($bad_sum, -1, 1)) ^ 1);
Arden::spew(Arden::log_path($copy), $bad_sum);
my $again = Arden::open_run(run => $copy);
is($again->last_seq, 3, 'a last record that fails its checksum is cut off');
is(-s Arden::log_path($copy), $last->{offset}, 'and the log ends where the record before it does');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), substr($log, 0, 40));
$again = Arden::open_run(run => $copy);
is($again->last_seq, 1, 'a log torn inside its header starts again with a header');
is(-s Arden::log_path($copy), 88, 'of 88 bytes');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), $log);
$again = Arden::open_run(run => $copy);
is($again->last_seq, 4, 'the whole log opens with every record');
is(-s Arden::log_path($copy), length $log, 'and is left as it was');

done_testing;
