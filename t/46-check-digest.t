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
$se->issue_pass(at => 100 + $_, person => $_, zones => [1]) for 1 .. 3;
$se->close;
my $log = Arden::log_path($run);

my $renamed = Arden::copy_data('city.txt' => sub { s/Arden-Pool/Arden-Baths/ or die });
my ($exit, $out, $err) = Arden::check($log, $renamed);
is($exit, 2, 'a log checked against other data exits 2');
like($err, qr/made from other data, the data digest differs/, 'and says why on standard error');
is($out, '', 'with no verdict on any rule');

($exit, $out, $err) = Arden::check($log, Arden::copy_data());
is($exit, 0, 'the same log against a copy of its data passes');

($exit, $out, $err) = Arden::check("$run/no-such-log.bin", $Arden::DATA);
is($exit, 2, 'a log that is not there exits 2');
like($err, qr/cannot open .*no-such-log\.bin/, 'and says so');

($exit, $out, $err) = Arden::check($log, "$run/no-such-data");
is($exit, 2, 'data that is not there exits 2');
like($err, qr/city\.txt: cannot read/, 'and names the file');

my $bytes = Arden::slurp($log);
my @records = LogWriter::read_log($log);
my $damaged = $bytes;
substr($damaged, $records[1]{offset} + 30, 1) = chr(ord(substr($damaged, $records[1]{offset} + 30, 1)) ^ 1);
Arden::spew("$run/damaged.bin", $damaged);
($exit, $out, $err) = Arden::check("$run/damaged.bin", $Arden::DATA);
is($exit, 2, 'a log with a damaged record before the last exits 2');
like($err, qr/record 2 fails its checksum/, 'and names the sequence');

Arden::spew("$run/empty.bin", '');
($exit, $out, $err) = Arden::check("$run/empty.bin", $Arden::DATA);
is($exit, 2, 'an empty log exits 2');

Arden::spew("$run/gap.bin", substr($bytes, 0, $records[2]{offset}) . substr($bytes, $records[3]{offset}));
($exit, $out, $err) = Arden::check("$run/gap.bin", $Arden::DATA);
is($exit, 2, 'a log with a record missing exits 2');
like($err, qr/sequence 4 follows 2, a gap/, 'and names the gap');

my $pid = open my $usage, '-|';
die "fork: $!" if !defined $pid;
if (!$pid) {
    open STDERR, '>&', \*STDOUT;
    exec $Arden::CHECK or exit 99;
}
my $said = do { local $/; <$usage> };
close $usage;
is($? >> 8, 2, 'no arguments exits 2');
like($said, qr/^usage: sport-events-check LOG DATA$/m, 'and prints how it is called');

done_testing;
