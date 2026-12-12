package LogWriter;

use strict;
use warnings;
use Digest::SHA ();
use File::Spec ();
use POSIX ();

our (%KIND, @TABLE);

BEGIN {
    %KIND = (HEADER => 1, SESSION_ADD => 2, PASS_ISSUE => 3, PASS_CANCEL => 4, SCAN => 5, MARK => 255);
    for my $n (0 .. 255) {
        my $c = $n;
        $c = $c & 1 ? ($c >> 1) ^ 0x82F63B78 : $c >> 1 for 1 .. 8;
        push @TABLE, $c;
    }
}

sub crc32c {
    my ($bytes) = @_;
    my $crc = 0xFFFFFFFF;
    $crc = $TABLE[ ($crc ^ $_) & 0xFF ] ^ ($crc >> 8) for unpack 'C*', $bytes;
    return $crc ^ 0xFFFFFFFF;
}

sub u64 {
    my ($n) = @_;
    my $high = POSIX::floor($n / 2**32);
    return pack 'VV', $n - $high * 2**32, $high & 0xFFFFFFFF;
}

sub record {
    my ($kind, $seq, $body) = @_;
    my $covered = pack('vv', $kind, 0) . u64($seq);
    return pack('V', length $body) . $covered . pack('VV', crc32c($covered . $body), 0) . $body;
}

sub data_digest {
    my ($dir) = @_;
    my $sum = Digest::SHA->new(256);
    for my $name (qw(city.txt sport.txt people.txt limits.txt)) {
        open my $fh, '<:raw', File::Spec->catfile($dir, $name) or die "cannot read $name: $!";
        local $/;
        my $bytes = <$fh>;
        $sum->add("$name\0", u64(length $bytes), $bytes);
    }
    return $sum->digest;
}

sub header {
    my (%o) = @_;
    my $digest = $o{digest} // data_digest($o{data});
    return record($KIND{HEADER}, 1, 'SEVLOG01' . pack('VV', $o{layout} // 1, 0) . $digest . ($o{run_id} // "\0" x 16));
}

sub session_add {
    my ($seq, %o) = @_;
    return record($KIND{SESSION_ADD}, $seq,
        pack('VVVV', $o{session}, $o{sport} // 1, $o{venue}, 0) . u64($o{at} // 0) . u64($o{start}) . u64($o{end})
            . u64($o{call} // $o{start} - 1800));
}

sub pass_issue {
    my ($seq, %o) = @_;
    my $zones = 0;
    $zones += 2**($_ - 1) for @{ $o{zones} };
    return record($KIND{PASS_ISSUE}, $seq, pack('VV', $o{pass}, $o{person} // 1) . u64($zones) . u64($o{at} // 0));
}

sub pass_cancel {
    my ($seq, %o) = @_;
    return record($KIND{PASS_CANCEL}, $seq, pack('VV', $o{pass}, 0) . u64($o{at} // 0));
}

sub scan {
    my ($seq, %o) = @_;
    return record($KIND{SCAN}, $seq,
        pack('VV', $o{scanner} // 1, $o{gate}) . u64($o{seq}) . pack('VCCv', $o{pass} // 0, $o{open} ? 1 : 0, $o{reason} // 0, 0)
            . u64($o{at} // 0));
}

sub write_log {
    my ($path, @records) = @_;
    open my $fh, '>:raw', $path or die "cannot write $path: $!";
    print {$fh} @records;
    close $fh or die "cannot write $path: $!";
    return $path;
}

sub read_log {
    my ($path) = @_;
    open my $fh, '<:raw', $path or die "cannot read $path: $!";
    local $/;
    my $bytes = <$fh>;
    close $fh;
    my ($at, @records) = (0);
    while ($at + 24 <= length $bytes) {
        my ($length, $kind, $flags, $low, $high, $crc) = unpack 'VvvVVV', substr($bytes, $at, 20);
        last if $at + 24 + $length > length $bytes;
        my $body = substr($bytes, $at + 24, $length);
        push @records, {
            offset => $at, size => 24 + $length, kind => $kind, seq => $high * 2**32 + $low, body => $body,
            crc_ok => $crc == crc32c(substr($bytes, $at + 4, 12) . $body) ? 1 : 0,
        };
        $at += 24 + $length;
    }
    return @records;
}

1;
