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
my $token = $se->issue_pass(at => 100, person => 3, zones => [ 1, 2 ])->{token};
$se->scan(at => 200 + $_, scanner => 1, seq => $_, gate => 1, token => $token) for 1 .. 3;
$se->close;

my $whole = Arden::slurp(Arden::log_path($run));
my $next = LogWriter::scan(6, scanner => 1, seq => 4, gate => 1, pass => 1, open => 1, at => 204);
my $torn = "$run/torn.bin";

for my $kept (1, 23, 24, 40, length($next) - 1) {
    Arden::spew($torn, $whole . substr($next, 0, $kept));
    my ($exit, $out, $err) = Arden::check($torn, $Arden::DATA);
    is($exit, 0, "a log with $kept bytes of a torn last record passes") or diag($out, $err);
    like($out, qr/^ignored a torn last record at byte ${\ length $whole}: record 6 is cut short/m, 'and says it ignored it, and where');
    like($out, qr/^read 5 records: 0 sessions, 1 passes, 3 scans$/m, 'the records before it are all read');
}

Arden::spew($torn, $whole . $next);
my ($exit, $out) = Arden::check($torn, $Arden::DATA);
is($exit, 0, 'the whole record passes');
unlike($out, qr/torn/, 'with no word of a torn record');
like($out, qr/^read 6 records/m, 'and is read');

my $damaged = $whole . $next;
substr($damaged, -1, 1) = chr(ord(substr($damaged, -1, 1)) ^ 1);
Arden::spew($torn, $damaged);
($exit, $out) = Arden::check($torn, $Arden::DATA);
is($exit, 0, 'a last record that fails its checksum is ignored as torn');
like($out, qr/^ignored a torn last record at byte \d+: record 6, the last, fails its checksum$/m, 'and the checker says so');
is(-s $torn, length $damaged, 'the checker leaves the log as it found it');

done_testing;
