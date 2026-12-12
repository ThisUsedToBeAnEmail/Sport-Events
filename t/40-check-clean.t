use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

ok(-x $Arden::CHECK, 'bin/sport-events-check is built') or BAIL_OUT("no checker at $Arden::CHECK: run make");

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
Arden::mixed($se, 150);
my $tables = Arden::tables($se);
$se->close;

my ($exit, $out, $err) = Arden::check(Arden::log_path($run), $Arden::DATA);
is($exit, 0, 'a log the engine wrote passes') or diag($out, $err);
is($err, '', 'with nothing on standard error');
like($out, qr/^C1 ok$/m, 'C1 holds: no venue held two sessions at once or without its changeover time');
like($out, qr/^C3 ok$/m, 'C3 holds: no gate opened for a pass outside its zones');
like($out, qr/^C4 ok$/m, 'C4 holds: no gate opened for a pass after it was cancelled');
like($out, qr/^C5 ok$/m, 'C5 holds: no scan was counted twice');
my ($records, $sessions, $passes, $scans) = $out =~ /^read (\d+) records: (\d+) sessions, (\d+) passes, (\d+) scans$/m;
is($records,  $tables->{last_seq},             'the checker read every record');
is($sessions, scalar @{ $tables->{sessions} }, 'and counts the sessions the engine holds');
is($passes,   scalar @{ $tables->{passes} },   'the passes');
is($scans,    scalar @{ $tables->{scans} },    'and the scans');
unlike($out, qr/torn|marks/, 'and says nothing of a torn record or a test mark');

my $fresh = Arden::run_dir();
Arden::open_run(run => $fresh)->close;
($exit, $out) = Arden::check(Arden::log_path($fresh), $Arden::DATA);
is($exit, 0, 'a log of the header alone passes');
like($out, qr/^read 1 records: 0 sessions, 0 passes, 0 scans$/m, 'and reads one record');

done_testing;
