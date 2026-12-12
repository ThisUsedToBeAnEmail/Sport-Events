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
my $third = $records[2];
is($third->{seq}, 3, 'the record to damage is sequence 3, with one after it');

my ($refused, $named, $untouched) = (0, 0, 0);
for my $at ($third->{offset} .. $third->{offset} + $third->{size} - 1) {
    my $copy = Arden::run_dir();
    my $damaged = $log;
    substr($damaged, $at, 1) = chr(ord(substr($damaged, $at, 1)) ^ 1);
    Arden::spew(Arden::log_path($copy), $damaged);
    my $again = eval { Arden::open_run(run => $copy) };
    $refused++ if !$again;
    if ($@ =~ /log\.bin: record 3 /) { $named++ }
    else { diag("byte $at: $@") }
    $untouched++ if Arden::slurp(Arden::log_path($copy)) eq $damaged;
}
is($refused,   $third->{size}, "a byte flipped at each of the $third->{size} offsets of record 3 refuses the open");
is($named,     $third->{size}, 'each refusal names sequence 3');
is($untouched, $third->{size}, 'and the log is left as it was found');

my $copy = Arden::run_dir();
my $damaged = $log;
substr($damaged, 30, 1) = chr(ord(substr($damaged, 30, 1)) ^ 0x40);
Arden::spew(Arden::log_path($copy), $damaged);
eval { Arden::open_run(run => $copy) };
like($@, qr/log\.bin: record 1 fails its checksum/, 'a byte flipped in the header names sequence 1');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), substr($log, 0, $third->{offset}) . substr($log, $third->{offset} + $third->{size}));
eval { Arden::open_run(run => $copy) };
like($@, qr/log\.bin: sequence 4 follows 2, a gap/, 'a record taken out refuses the open and names the gap');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), substr($log, 0, $third->{offset}) . LogWriter::record(77, 3, 'what') . LogWriter::record(3, 4, $records[3]{body}));
eval { Arden::open_run(run => $copy) };
like($@, qr/log\.bin: record 3 is of kind 77/, 'a kind the layout does not know refuses the open');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), substr($log, $records[1]{offset}));
eval { Arden::open_run(run => $copy) };
like($@, qr/log\.bin: sequence 2 follows 0, a gap|log\.bin: record 1 is not the header/, 'a log with no header refuses the open');

$copy = Arden::run_dir();
Arden::spew(Arden::log_path($copy), $log . LogWriter::header(data => $Arden::DATA));
eval { Arden::open_run(run => $copy) };
like($@, qr/log\.bin: sequence 1 follows 4, a gap/, 'a second header refuses the open');

done_testing;
