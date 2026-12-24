# Run with arm-none-eabi-gdb -nx -batch -x tools/test-nor-sram.gdb
# against a paused QEMU SG2 with a fresh TextShell image and an empty C drive.
set pagination off
set confirm off
set debuginfod enabled off
target remote 127.0.0.1:1234
set $entry = 0x63031000
thbreak *$entry
continue
maintenance packet Qqemu.PhyMemMode:1
set $l1 = $TTBR0_EL1 & 0xffffc000
set $pde = *(unsigned int*)($l1 + ($entry >> 20) * 4)
set $l2 = $pde & 0xfffffc00
set $pte = *(unsigned int*)($l2 + (($entry >> 12) & 255) * 4)
maintenance packet Qqemu.PhyMemMode:0
if ($pde & 3) != 1 || ($pte & 0xfffff003) != 0x83002
    printf "Unexpected NOR mapping L1=%x L2=%x\n", $pde, $pte
    quit 1
end

set $seen = 0
set $count = 0
while $pc == $entry && $count < 100
    set $cmd = *(unsigned short*)($r0 + 12)
    set $data = *(unsigned int*)($r0 + 4)
    set $return_pc = (unsigned int)$lr
    hbreak *$return_pc
    continue
    delete breakpoints
    printf "NOR command %x returned %x\n", $cmd, $r0
    if (unsigned int)$pc != $return_pc || $r0 != 0x80
        quit 1
    end
    if $cmd == 0x98
        set $qry = (unsigned short*)$data + 16
        if $qry[0] != 0x51 || $qry[1] != 0x52 || $qry[2] != 0x59
            printf "Missing CFI QRY signature\n"
            quit 1
        end
        set $seen = $seen | 1
    end
    if $cmd == 0x60
        set $seen = $seen | 2
    end
    if $cmd == 0x20
        set $seen = $seen | 4
    end
    if $cmd == 0xe9
        set $seen = $seen | 8
    end
    if $seen == 15
        printf "PASS NOR commands from SRAM\n"
        detach
        quit 0
    end
    set $count = $count + 1
    thbreak *$entry
    continue
end
quit 1
