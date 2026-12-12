use strict;
use warnings;
use Test::More;
use Sport::Events;

my $header = do {
    open my $fh, '<', 'src/se.h' or die "cannot read src/se.h: $!";
    local $/;
    <$fh>;
};
my ($in_c) = $header =~ /#define\s+SE_VERSION\s+"([^"]+)"/;

ok(defined $in_c, 'src/se.h defines SE_VERSION');
is(Sport::Events::engine_version(), $in_c, 'engine_version gives the string se_version returns');
is(Sport::Events::engine_version(), $Sport::Events::VERSION, 'the engine and the module carry one version');
like(Sport::Events::_test_hooks(), qr/\A[01]\z/, 'the build says whether it holds the test hooks');

done_testing;
