package Sport::Events;

use 5.010;
use strict;
use warnings;

our $VERSION = '0.01';

require XSLoader;
XSLoader::load('Sport::Events', $VERSION);

1;

__END__

=head1 NAME

Sport::Events - run a multi sport event: sessions at venues, signed passes and gate scans, every change in a log

=head1 VERSION

Version 0.01

=head1 SYNOPSIS

    use Sport::Events;

    my $se = Sport::Events->open(
        run  => '/var/run/arden',
        data => 'data/arden',
        key  => $key,
    );

    my $session = $se->schedule(
        at => 0, session => 1, sport => 1, venue => 1,
        start => 36000, end => 43200, call => 34200,
    );

    my $pass = $se->issue_pass(at => 30000, person => 3, zones => [ 1, 2 ]);

    my $scan = $se->scan(
        at => 34000, scanner => 7, seq => 1, gate => 1,
        token => $pass->{token},
    );
    print $scan->{open} ? "open\n" : "refused: $scan->{reason}\n";

    $se->cancel_pass(at => 43200, pass => $pass->{pass});

=head1 DESCRIPTION

Sport::Events runs the day to day of a sporting event of any size. A city, its
venues, zones and gates, its sports and its people are read from data files, so
one build serves one sport at one venue or a full games.

A session is scheduled at a venue, and a venue holds one session at a time with
its changeover time between them. Each person is issued a signed pass that lists
the zones they may enter. Each entry is a scan at a gate, which opens for a pass
that covers the gate's zone and has not been cancelled. A scan that arrives twice
is counted once and gets its first answer both times.

Every change is written to a log and synced to disk before the call returns. The
state sits in a region of memory shared by every process that opens the same run
directory, so several worker processes serve one event. A worker that is killed
loses nothing: the next call in any process brings the region up to the log.

Time is simulated. Every call carries C<at>, whole seconds since the start of the
event's day 0, and the clock of the machine is never read. A run of sixteen days
can be driven as fast as the machine allows.

=head1 THE RUN DIRECTORY AND THE DATA

C<run> is a directory that holds the event's log, F<log.bin>, and the shared
region, F<region.bin>. The region is made from the data and the log, and is made
again from them when it is removed.

C<data> is a directory of four text files, F<city.txt>, F<sport.txt>,
F<people.txt> and F<limits.txt>. Each line is a record: a kind, then C<key=value>
pairs separated by single spaces.

    city name=Arden day0=2027-07-20 tz=+0100
    zone id=1 name=field-of-play
    venue id=1 name=Arden-Stadium changeover=3600 capacity=40000 x=420 y=310
    gate id=1 venue=1 zone=1 name=stadium-field
    sport id=1 name=athletics
    event id=1 sport=1 name=100m
    person id=1 name=Ada-Okoro role=athlete sport=1
    limits sessions=64 passes=256 scans=4096

A blank line and a line that starts with C<--> are skipped. A line that cannot be
read is refused with its file, its line number and the key at fault. A log
remembers the data it was made from and opens only against that data.

=head1 CONSTRUCTOR

=head2 open

    my $se = Sport::Events->open(run => $dir, data => $dir, key => $key);

Opens a run, making its log and region on first use. C<key> signs the passes and
is at least 32 bytes. Every process that serves the run opens it with the same
key. Croaks when the data cannot be read, when the log was made from other data,
or when the log is damaged before its last record. A last record that was cut
short by a crash is removed, since no caller was ever answered for it.

=head1 CHANGES

Each change returns a hash reference. C<< ok => 1 >> comes with C<seq>, the
sequence number of its record in the log. C<< ok => 0 >> comes with C<reason>, and
means that nothing changed and nothing was logged. A call croaks only for
arguments it cannot use.

=head2 schedule

    my $got = $se->schedule(
        at => $at, session => $id, sport => $id, venue => $id,
        start => $start, end => $end, call => $call,
    );

Schedules a session. C<call> is the time athletes report to the call room and
comes before C<start>. Reasons for a refusal: C<unknown_venue>, C<unknown_sport>,
C<session_exists>, C<times> (the end is not after the start), C<call>, C<overlap>
(another session holds the venue then), C<changeover> (it starts or ends inside
the venue's changeover time of another session) and C<full>. C<overlap>,
C<changeover> and C<session_exists> name the other session in C<with>. A session
that starts exactly the changeover time after another is accepted.

=head2 issue_pass

    my $got = $se->issue_pass(at => $at, person => $id, zones => [ 1, 2 ]);

Issues a pass for a person and a set of zones. Returns C<pass>, the pass id, and
C<token>, the signed text a scanner presents. Reasons for a refusal:
C<unknown_person>, C<no_zones>, C<unknown_zone> (named in C<zone>) and C<full>.

=head2 cancel_pass

    my $got = $se->cancel_pass(at => $at, pass => $id);

Cancels a pass. It stops opening gates from the next scan. Reasons for a refusal:
C<unknown_pass> and C<already_cancelled>.

=head2 scan

    my $got = $se->scan(
        at => $at, scanner => $id, seq => $n, gate => $id, token => $token,
    );

One scan of a pass at a gate. A scan is known by its scanner and the scanner's
own sequence number. Returns C<open> (1 or 0), C<reason> (undef when the gate
opens), C<duplicate>, C<pass>, C<at> and C<log_seq>. C<ok> says the same as
C<open>.

The reasons a gate stays shut: C<forged> (the token is not one this key signed),
C<unknown_pass>, C<cancelled>, C<unknown_gate>, C<zone> (the gate's zone is not
on the pass) and C<full>. Every answer is logged.

A scan seen before returns its first answer with C<< duplicate => 1 >>, whatever
gate or token it carries the second time, and nothing more is logged.

=head1 READERS

=head2 city

A hash reference of C<name>, C<day0> and C<tz>.

=head2 zones

=head2 venues

=head2 gates

=head2 sports

=head2 events

=head2 people

Each returns an array reference of hash references, one a record of the data, in
order of id, with the keys the data gives.

=head2 limits

A hash reference of C<sessions>, C<passes> and C<scans>, the room the run has for
each.

=head2 person

    my $person = $se->person($id);

One person with C<passes>, the passes issued to them, or undef.

=head2 sessions

The sessions in the order they were scheduled, each with C<id>, C<sport>,
C<venue>, C<start>, C<end>, C<call>, C<at> and C<seq>.

=head2 passes

=head2 pass

    my $pass = $se->pass($id);

Every pass, or one. A pass has C<id>, C<person>, C<zones>, C<issued_at>,
C<cancelled>, C<cancelled_at>, C<token> and C<seq>.

=head2 scans

=head2 scans_for_pass

    my $scans = $se->scans_for_pass($id);

Every scan, or the scans that named one pass, in the order they were logged. A
scan has C<scanner>, C<seq>, C<gate>, C<pass>, C<open>, C<reason>, C<at> and
C<log_seq>.

=head2 last_seq

The sequence number of the last record in the log.

=head2 close

Lets go of the run. A handle that goes out of scope does the same.

=head1 FUNCTIONS

=head2 engine_version

    my $version = Sport::Events::engine_version();

The version of the engine the module was built with.

=head1 THE CHECKER

The distribution builds F<bin/sport-events-check>, a program of its own that reads
a log and the data and confirms the rules held.

    sport-events-check run/log.bin data/arden

It prints one line a rule, C<C1 ok> or C<C1 FAIL seq 412:> and what broke it, and
exits 0 when every rule holds, 1 when one fails and 2 when the log or the data
cannot be read.

    C1  no venue held two sessions at once or without its changeover time
    C3  no gate opened for a pass outside its zones
    C4  no gate opened for a pass after it was cancelled
    C5  no scan was counted twice

=head1 AUTHOR

LNATION, C<< <email at lnation.org> >>

=head1 BUGS

Please report any bugs or feature requests to C<bug-sport-events at rt.cpan.org>,
or through the web interface at
L<https://rt.cpan.org/NoAuth/ReportBug.html?Queue=Sport-Events>.

=head1 SUPPORT

You can find documentation for this module with the perldoc command.

    perldoc Sport::Events

=head1 LICENSE AND COPYRIGHT

This software is Copyright (c) 2026 by LNATION.

This is free software, licensed under:

  The MIT License

=cut
