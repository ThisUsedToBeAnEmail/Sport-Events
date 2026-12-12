use 5.010;
use strict;
use warnings;
use ExtUtils::MakeMaker;

my @engine  = qw(se data region sha256 crc32c log_read log session pass gate);
my @checker = qw(check log_read crc32c sha256 data);
my @headers = map { "src/$_.h" } qw(se se_data se_region se_log sha256 crc32c);

WriteMakefile(
    NAME             => 'Sport::Events',
    AUTHOR           => 'LNATION <email@lnation.org>',
    VERSION_FROM     => 'lib/Sport/Events.pm',
    ABSTRACT_FROM    => 'lib/Sport/Events.pm',
    LICENSE          => 'mit',
    MIN_PERL_VERSION => '5.010',
    TEST_REQUIRES    => { 'Test::More' => '0.88' },
    OBJECT           => join(' ', 'Events$(OBJ_EXT)', map { "src/$_\$(OBJ_EXT)" } @engine),
    INC              => '-Isrc',
    DEFINE           => $ENV{SE_TEST_HOOKS} ? '-DSE_TEST_HOOKS' : '',
    macro            => { TARFLAGS => '--format=ustar -c -v -f' },
    clean            => { FILES => 'src/*$(OBJ_EXT) bin/sport-events-check$(EXE_EXT) ctest' },
);

sub MY::postamble {
    my $check = 'bin/sport-events-check$(EXE_EXT)';
    my $make  = "SE_HEADERS = @headers\n\n";
    $make .= "Events\$(OBJ_EXT) : \$(SE_HEADERS)\n\n";
    for my $name (@engine) {
        $make .= "src/$name\$(OBJ_EXT) : src/$name.c \$(SE_HEADERS)\n"
               . "\t\$(CCCMD) \$(CCCDLFLAGS) \"-I\$(PERL_INC)\" \$(PASTHRU_DEFINE) \$(DEFINE) src/$name.c -o \$\@\n\n";
    }
    my $sources = join ' ', map { "src/$_.c" } @checker;
    $make .= "pure_all :: $check\n\n"
           . "$check : $sources \$(SE_HEADERS)\n"
           . "\t\$(MKPATH) bin\n"
           . "\t\$(CC) \$(CCFLAGS) \$(OPTIMIZE) -Isrc $sources \$(LDFLAGS) -o \$\@\n\n";
    my $all = join ' ', map { "src/$_.c" } @engine;
    $make .= "SE_SANITIZE = -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer\n\n"
           . "ctest : FORCE\n"
           . "\t\$(RM_RF) ctest\n"
           . "\t\$(MKPATH) ctest/run\n"
           . "\t\$(CC) \$(SE_SANITIZE) -DSE_TEST_HOOKS -Isrc t/c/ctest.c $all -o ctest/se_ctest\$(EXE_EXT)\n"
           . "\t\$(CC) \$(SE_SANITIZE) -Isrc $sources -o ctest/se_check\$(EXE_EXT)\n"
           . "\t./ctest/se_ctest\$(EXE_EXT) t/data/arden ctest/run\n"
           . "\t./ctest/se_check\$(EXE_EXT) ctest/run/log.bin t/data/arden\n\n";
    return $make;
}
