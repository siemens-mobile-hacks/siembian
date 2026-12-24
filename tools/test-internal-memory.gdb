# Start a fresh TextShell image with --gdb, then run in batch mode.
set pagination off
set confirm off
set debuginfod enabled off
target remote 127.0.0.1:1234

define check_page
    set $va = (unsigned int)$arg0
    set $pde = *(unsigned int*)($l1 + ($va >> 20) * 4)
    set $l2 = $pde & 0xfffffc00
    if ($pde & 3) != 1 || $l2 < 0x8c000 || $l2 >= 0x96000
        printf "L2 outside SRAM for %x, PDE=%x\n", $va, $pde
        quit 1
    end
    set $pte = *(unsigned int*)($l2 + (($va >> 12) & 255) * 4)
    if ($pte & 0xfffff003) != ($arg1 | 2)
        printf "Wrong page for %x, PTE=%x\n", $va, $pte
        quit 1
    end
end

thbreak *0xffff0018
continue
set $l1 = $TTBR0_EL1 & 0xffffc000
if $l1 != 0x88000 || $ITCM_REGION != 0x10011 || $DTCM_REGION != 0x12011
    info registers TTBR0_EL1 ITCM_REGION DTCM_REGION
    quit 1
end
maintenance packet Qqemu.PhyMemMode:1
check_page 0xffff0000 0x10000
check_page 0x63033000 0x11000
check_page 0x60039000 0x12000
check_page 0x6003b000 0x13000
check_page 0x63030000 0x82000
check_page 0x63031000 0x83000
check_page 0x63034000 0x84000
check_page 0x6301f000 0xf4500000
check_page 0x63020000 0xf0000000
set $page = 0x8c000
while $page < 0x96000
    set $pte = *(unsigned int*)(0x8c000 + (($page - 0x8c000) >> 10))
    if ($pte & 0xfffff003) != ($page | 2)
        printf "Missing L2 pool page %x\n", $page
        quit 1
    end
    set $page = $page + 4096
end
maintenance packet Qqemu.PhyMemMode:0

thbreak *0x63033000
continue
if $pc != 0x63033000 || ($cpsr & 31) != 18 || $sp < 0x60039000 || $sp >= 0x6003a000
    info registers pc sp cpsr
    quit 1
end
thbreak *0x63034000
continue
if $pc != 0x63034000
    quit 1
end

# Light sleep uses MCR p15,0,r2,c7,c0,4 (WFI).
find /w 0x63030000, +4096, 0xee072f90
if $numfound != 1
    quit 1
end
set $wfi = $_
thbreak *$wfi
continue
if $pc != $wfi
    quit 1
end
printf "PASS SRAM tables, clocks and sleep, TCM vectors, IRQ dispatch and stacks\n"
detach
