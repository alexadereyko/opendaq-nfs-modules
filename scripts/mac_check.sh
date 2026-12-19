#!/bin/bash
# The scenario of mount_check.sh on a Mac, for a tree that is already mounted: mac_check.sh <mount point>
export D=$1 CH=$1/Dev/RefDev0/IO/AI/RefCh0
t() { perl -e 'alarm shift; exec @ARGV' "$@"; }; export -f t
check() { local got; got=$(t 20 bash -c "$2" 2>&1); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: got '${got:0:300}', expected '$3'"; fi; }
check "whole tree is readable" 'find $D -type f ! -name "data.*" -exec cat {} + > /dev/null && echo fine' 'fine'
check "set a selection" 'echo Rect > $CH/props/Waveform; cat $CH/props/Waveform' 'Rect'
check "set a number" 'echo 2.5 > $CH/props/Amplitude; cat $CH/props/Amplitude' '2.5'
check "shorter value" 'echo 1 > $CH/props/Amplitude; cat $CH/props/Amplitude' '1'
check "wrong value" 'echo Nonsense > $CH/props/Waveform && echo accepted' '*Invalid argument*'
check "value is unchanged" 'cat $CH/props/Waveform' 'Rect'
check "read-only property" 'echo x > $CH/props/TestReadOnly && echo accepted' '*ermission denied*'
check "domain link" 'cat $CH/Sig/AI0/time/unit' 's'
check "last changes" 'a=$(cat $CH/Sig/AI0/last); for i in 1 2 3 4 5; do sleep .3; b=$(cat $CH/Sig/AI0/last); [ "$a" != "$b" ] && echo fine && break; done' 'fine'
check "cat ends" 'cat $CH/Sig/AI0/data.csv | head -1' '20??-*,*[0-9]*'
check "cat sees growth" 'a=$(cat $CH/Sig/AI0/data.csv | wc -l); sleep 2; b=$(cat $CH/Sig/AI0/data.csv | wc -l); (( b-a > 1500 && b-a < 3000 )) && echo fine || echo $a $b' 'fine'
check "tail -f, 5 s" 'n=$( (t 5 tail -n 0 -f $CH/Sig/AI0/data.csv ) 2>/dev/null | wc -l); (( n > 3000 && n < 6500 )) && echo fine || echo $n lines' 'fine'
check "tail -F, 5 s" 'n=$( (t 5 tail -n 0 -F $CH/Sig/AI0/data.csv ) 2>/dev/null | wc -l); (( n > 3000 && n < 6500 )) && echo fine || echo $n lines' 'fine'
check "no gaps" 'head -1 $CH/Sig/AI0/data.xy > /dev/null; sleep 2; cat $CH/Sig/AI0/data.xy | awk "NR > 1 && (\$1 - p < 0.0009 || \$1 - p > 0.0011) { bad++ } { p = \$1 } END { print (NR > 1000 && !bad) ? \"fine\" : NR \" lines, \" bad \" gaps\" }"' 'fine'
check "device table" 'head -1 $D/Dev/RefDev0/data.csv; sleep 1; tail -n 1 $D/Dev/RefDev0/data.csv' $'time,RefCh0/AI0,RefCh1/AI1\n20*,*[0-9],*[0-9]'
check "add a block" 'mkdir $D/FB/RefFBModuleFFT && ls $D/FB' 'RefFBModuleFFT'
check "unknown block" 'mkdir $D/FB/Nonsense' '*Invalid argument'
check "connect" 'ln -s $CH/Sig/AI0 $D/FB/RefFBModuleFFT/IP/Input && cat $D/FB/RefFBModuleFFT/IP/Input/unit' 'V'
check "spectrum" 'f=$(echo $D/FB/RefFBModuleFFT/Sig/*Ampl*/data.csv); head -1 $f > /dev/null; sleep 2; tail -n 1 $f | tr "," "\n" | wc -l | tr -d " "' '[1-9]??*'
check "disconnect" 'rm $D/FB/RefFBModuleFFT/IP/Input && cat $D/FB/RefFBModuleFFT/IP/.ports' 'Input free'
check "remove the block" 'rmdir $D/FB/RefFBModuleFFT && ls $D/FB' ''
