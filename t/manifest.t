use strict;
use warnings;
use Test::More;
use ExtUtils::Manifest ();

local $ExtUtils::Manifest::Quiet = 1;

my @missing = ExtUtils::Manifest::manicheck();
is_deeply(\@missing, [], 'every file in MANIFEST is there');

my @extra = ExtUtils::Manifest::filecheck();
is_deeply(\@extra, [], 'every file there is in MANIFEST or MANIFEST.SKIP');

my $listed = ExtUtils::Manifest::maniread();
is_deeply([ grep { m{\Atools/} } keys %$listed ], [], 'nothing under tools/ is shipped');
ok(exists $listed->{LICENSE}, 'LICENSE is shipped');

done_testing;
