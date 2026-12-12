use strict;
use warnings;
use Test::More;
use FindBin ();
use lib "$FindBin::Bin/lib";
use Arden;
use Sport::Events;

sub tables {
    my ($se) = @_;
    return { map { $_ => $se->$_ } qw(city zones venues gates sports events people limits last_seq) };
}

my $run = Arden::run_dir();
my $se = Arden::open_run(run => $run);
my $first = tables($se);
ok(-s Arden::region_path($run), 'the region file is made in the run directory');
ok(-s Arden::log_path($run),    'the log file is made in the run directory');
$se->close;
eval { $se->venues };
like($@, qr/the run is closed/, 'a closed run croaks');

$se = Arden::open_run(run => $run);
is_deeply(tables($se), $first, 'open, close, open again gives the same tables');
my $second = Arden::open_run(run => $run);
is_deeply(tables($second), $first, 'a second handle in one process maps the same tables');
undef $second;
undef $se;

my $size = -s Arden::region_path($run);
unlink Arden::region_path($run) or die $!;
$se = Arden::open_run(run => $run);
is(-s Arden::region_path($run), $size, 'a region file that was removed is made again, the same size');
is_deeply(tables($se), $first, 'and holds the same tables');
undef $se;

my $region = Arden::slurp(Arden::region_path($run));
is(substr($region, 0, 8), 'SEVREG01', 'the region starts with its magic number');

my $other_layout = $region;
substr($other_layout, 8, 4) = pack 'L', 2;
Arden::spew(Arden::region_path($run), $other_layout);
eval { Arden::open_run(run => $run) };
like($@, qr/region\.bin: layout version 2, this engine reads version 1/, 'a region of another layout version is refused by name');

my $not_region = $region;
substr($not_region, 0, 8) = 'NOTAREGN';
Arden::spew(Arden::region_path($run), $not_region);
eval { Arden::open_run(run => $run) };
like($@, qr/region\.bin: .* is not a region file/, 'a file that is not a region is refused');

Arden::spew(Arden::region_path($run), substr($region, 0, length($region) - 48));
eval { Arden::open_run(run => $run) };
like($@, qr/region\.bin: .* is not the size its head gives/, 'a region cut short is refused');

Arden::spew(Arden::region_path($run), $region);
unlink Arden::log_path($run) or die $!;
my $renamed = Arden::copy_data('city.txt' => sub { s/Arden-Pool/Arden-Baths/ });
eval { Arden::open_run(run => $run, data => $renamed) };
like($@, qr/region\.bin: made from other data/, 'a region of another data digest is refused by name');

$se = Arden::open_run(run => $run);
is_deeply(tables($se), $first, 'the region still opens against its own data');

done_testing;
