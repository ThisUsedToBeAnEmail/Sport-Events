use strict;
use warnings;
use Test::More;

use_ok('Sport::Events');
diag("Sport::Events $Sport::Events::VERSION from $INC{'Sport/Events.pm'}");
can_ok('Sport::Events', qw(open close schedule issue_pass cancel_pass scan venues sessions person last_seq));

done_testing;
