use strict;
use warnings;
use Test::More;
use File::Find ();
use Pod::Checker ();

my @files;
File::Find::find({ wanted => sub { push @files, $_ if /\.pm\z/ }, no_chdir => 1 }, 'lib');

for my $file (sort @files) {
    my $checker = Pod::Checker->new(-quiet => 1, -warnings => 1);
    open my $sink, '>', \my $said or die $!;
    $checker->parse_from_file($file, $sink);
    is($checker->num_errors, 0, "$file: has POD, and it is without errors") or diag($said);
}

done_testing;
