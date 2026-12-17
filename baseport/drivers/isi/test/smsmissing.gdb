set pagination off
set confirm off
set architecture arm
target remote build/simcheck.gdb
set $i = 0
while $i < 5
    tbreak *'TSimCard::Select(unsigned short, TDes8&)' if $r1 == 0x6f3c
    continue
    set $r1 = 0x6ffe
    set $return_pc = (unsigned int)$lr
    tbreak *$return_pc
    continue
    if (unsigned int)$pc != $return_pc || (int)$r0 != -1
        printf "Unexpected SELECT result %d\n", $r0
        quit 1
    end
    set $i = $i + 1
end
detach
