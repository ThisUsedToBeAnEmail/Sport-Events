use strict;
use warnings;
use Test::More;
use File::Find ();

my @modules;
File::Find::find({ wanted => sub { push @modules, $_ if /\.pm\z/ }, no_chdir => 1 }, 'lib');

sub slurp {
    my ($path) = @_;
    open my $fh, '<:encoding(UTF-8)', $path or die "cannot read $path: $!";
    local $/;
    return scalar <$fh>;
}

for my $file (sort @modules) {
    my $text = slurp($file);
    my ($code, $pod) = split /^__END__$/m, $text, 2;
    my @comments = grep { /^\s*#/ } split /\n/, $code;
    is(scalar @comments, 0, "$file: no # comment in the code");
    unlike($code, qr/^=\w+/m, "$file: no POD above __END__");
    ok(defined $pod && $pod =~ /^=head1 NAME/m, "$file: POD after __END__");
    my $prose = join "\n", grep { !/^\s/ } split /\n/, $pod // '';
    unlike($prose, qr/\x{2014}/, "$file: no em dash in the POD");
    unlike($prose, qr/;/, "$file: no semicolon in the POD prose");
}

my $readme = slurp('README');
unlike($readme, qr/\x{2014}/, 'README: no em dash');
unlike(join("\n", grep { !/^\s/ } split /\n/, $readme), qr/;/, 'README: no semicolon in the prose');

done_testing;
