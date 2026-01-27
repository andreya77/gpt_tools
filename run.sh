#!/usr/bin/env bash
orig_disk=/dev/disk/by-id/nvme-eui.ace42e004ab61b822ee4ac0000000001
copy_disk=/dev/sda
gpt_tool=./gt
s=0
d=0
msg=""
function copy_data(){
    from=$1; shift
    len=$1; shift
    to=$1; shift
if [ $from != $s ]; then echo src skipped $(($from - $s)); fi
if [ $to != $d ]; then echo dst skipped $(($to - $d)); fi
s=$(($from + $len))
d=$(($to + $len))
echo $msg
echo sudo dd if=$orig_disk of=$copy_disk count=$len skip=$from seek=$to conv=notrunc status=progress
}
sudo $gpt_tool -v disk_info $orig_disk
sudo $gpt_tool -v part_info $orig_disk -1
sudo $gpt_tool -v disk_info $copy_disk
sudo $gpt_tool -f copy_tables  $orig_disk $copy_disk

# !!!!!!!!!!!!!!!!!!!!!!! ONE OF OPTIONS !!!!!!!!!!!!!!!!!!!!!!!!!!!
# !!!!If we want to keep the size and resize with other tools
#sudo $gpt_tool -f set_entry $copy_disk 3 7809940480 7814036479
#sudo $gpt_tool -f set_entry $copy_disk 4 3898078720 4903126527

# !!!! If we want to change the sizes
sudo $gpt_tool -f set_entry $copy_disk 3 7809940480 7814036479
sudo $gpt_tool -f set_entry $copy_disk 4 3898078720 7809940479
# !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!

msg="Copying part 0 (EFI)"
# 1 part0 (EFI): 2048+532480(=532528) -> 2048
copy_data 2048    532480     2048

msg="Copying part 1 (MS reserved)"
# 2 part1 (M$ res): 534528+32768(=567296) -> 534528
copy_data 534528  32768      534528

msg="Copying part 2 (windows)"
# 3 part2 (M$ data) 567296+990697472(=991264768) -> 567296
# reserve 2906813952 to expand MS, so new len 991264768+2906813952(=3897511424)
copy_data 567296 990697472 567296

msg="Copying part 4 (linux)"
# src: 567296+990697472 = 991264768
# dst: 567296+3897511424 = 3897511424
# reserve 2906813952 to linux, so new len 1005047808+2906813952(=3911861760)
copy_data 991264768 1005047808 3898078720

msg="Copying part 3 (windows recovery)"
# src 991264768+1005047808 = 1996312576
# dst 3898078720+3911861760=7809940480
# len is same: 4096000
copy_data 1996312576 4096000 7809940480

msg="Copying not used at end"
# Some data did not belong to any partition. Let's copy it too
copy_data 2000408576 654 7814036480
