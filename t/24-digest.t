use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
$se->issue_pass(at => 10, person => 1, zones => [1]);
$se->close;

my $renamed = Arden::copy_data('city.txt' => sub { s/Arden-Pool/Arden-Baths/ or die 'no venue to rename' });

eval { Arden::open_run(run => $run, data => $renamed) };
like($@, qr/log\.bin: made from other data, the data digest differs/, 'a log made from the arden data refuses data with one venue renamed');

unlink Arden::region_path($run) or die $!;
eval { Arden::open_run(run => $run, data => $renamed) };
like($@, qr/log\.bin: made from other data, the data digest differs/, 'and refuses it with no region file beside it');
ok(!-e Arden::region_path($run), 'no region is made for a log that was refused');

my $same = Arden::copy_data();
my $again = Arden::open_run(run => $run, data => $same);
is(scalar @{ $again->passes }, 1, 'the same log opens against a copy of the data byte for byte');

my $limits = Arden::copy_data('limits.txt' => sub { s/passes=256/passes=257/ or die });
eval { Arden::open_run(run => $run, data => $limits) };
like($@, qr/made from other data/, 'other limits are other data');

done_testing;
