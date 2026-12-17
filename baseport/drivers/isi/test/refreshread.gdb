set pagination off
set confirm off
set architecture arm
target remote build/simcheck.gdb
tbreak *'TSimCard::RefreshFiles()'
continue
tbreak *'TSimCard::ReadFile(unsigned short, TDes8&)' if $r1 == 0x6f38
continue
set $command = &'DPmb8876Sim::Command(unsigned char, unsigned char, unsigned char, TDesC8 const&, TDes8&)'
tbreak *$command if $r1 == 0xb0
continue
set $rx = *(unsigned int **)($sp + 4)
set $r3 = *$rx & 0x0fffffff
set $return_pc = (unsigned int)$lr
tbreak *$return_pc
continue
printf "READ BINARY returned %x\n", $r0
if (unsigned int)$pc != $return_pc || $r0 != 0x6b00
    quit 1
end
tbreak *$command
continue
set $tx = *(unsigned char **)$sp
if $r1 != 0x14 || *(unsigned int *)$tx != 0x3000000d
    echo Expected a 13-byte TERMINAL RESPONSE\n
    quit 1
end
set $expected = {0x81, 3, 2, 1, 1, 0x82, 2, 0x82, 0x81, 0x83, 2, 0x20, 0}
set $i = 0
while $i < 13
    if $tx[8 + $i] != $expected[$i]
        printf "Unexpected TERMINAL RESPONSE byte %d: %x\n", $i, $tx[8 + $i]
        quit 1
    end
    set $i = $i + 1
end
set $return_pc = (unsigned int)$lr
tbreak *$return_pc
continue
printf "TERMINAL RESPONSE returned %x\n", $r0
if (unsigned int)$pc != $return_pc || $r0 != 0x9000
    quit 1
end
detach
