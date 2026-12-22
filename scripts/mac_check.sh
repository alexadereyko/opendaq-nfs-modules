#!/bin/bash
# The scenario of mount_check.sh on a Mac, for a tree that is already mounted: mac_check.sh <mount point>
export D=$1 AI=$1/Dev/RefDev0/IO/AI CH=$1/Dev/RefDev0/IO/AI/RefCh0
t() { perl -e 'alarm shift; exec @ARGV' "$@"; }; export -f t
check() { local got; got=$(t 20 bash -c "$2" 2>&1); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: got '${got:0:300}', expected '$3'"; fi; }
check "whole tree is readable" 'find $D -type f ! -name data.csv -exec cat {} + > /dev/null && echo fine' 'fine'
check "set a selection" 'echo Rect > $CH/props/Waveform; cat $CH/props/Waveform' 'Rect'
check "set a number" 'echo 2.5 > $CH/props/Amplitude; cat $CH/props/Amplitude' '2.5'
check "shorter value" 'echo 1 > $CH/props/Amplitude; cat $CH/props/Amplitude' '1'
check "wrong value" 'echo Nonsense > $CH/props/Waveform && echo accepted' '*Invalid argument*'
check "value is unchanged" 'cat $CH/props/Waveform' 'Rect'
check "read-only property" 'echo x > $CH/props/TestReadOnly && echo accepted' '*ermission denied*'
check "domain signal" 'grep -c 1970-01-01 $CH/Sig/AI0/DomainSignal/Descriptor' '1'
check "last changes" 'a=$(cat $CH/Sig/AI0/LastValue); for i in 1 2 3 4 5; do sleep .3; b=$(cat $CH/Sig/AI0/LastValue); [ "$a" != "$b" ] && echo fine && break; done' 'fine'
check "cat ends" 'cat $CH/Sig/AI0/data.csv | head -1' '20??-*,*[0-9]*'
check "cat sees growth" 'a=$(cat $CH/Sig/AI0/data.csv | wc -l); sleep 2; b=$(cat $CH/Sig/AI0/data.csv | wc -l); (( b-a > 1500 && b-a < 3000 )) && echo fine || echo $a $b' 'fine'
check "tail -f, 5 s" 'n=$( (t 5 tail -n 0 -f $CH/Sig/AI0/data.csv ) 2>/dev/null | wc -l); (( n > 3000 && n < 6500 )) && echo fine || echo $n lines' 'fine'
check "tail -F, 5 s" 'n=$( (t 5 tail -n 0 -F $CH/Sig/AI0/data.csv ) 2>/dev/null | wc -l); (( n > 3000 && n < 6500 )) && echo fine || echo $n lines' 'fine'
check "attribute" 'echo Left > $CH/Name; cat $CH/Name; echo RefCh0 > $CH/Name' 'Left'
check "two signals joined by time" 'A=$CH/Sig/AI0/data.csv; B=$AI/RefCh1/Sig/AI1/data.csv; head -1 $A $B > /dev/null; sleep 1; LC_ALL=C join -t, <(cat $A) <(cat $B) | tail -n 1' '20*,*[0-9],*[0-9]'
check "add a block" 'mkdir $D/FB/fft && ln -s RefFBModuleFFT $D/FB/fft/FunctionBlockType && ls $D/FB' 'fft'
check "unknown block" 'mkdir $D/FB/bad; ln -s Nonsense $D/FB/bad/FunctionBlockType; rmdir $D/FB/bad' '*Invalid argument'
check "connect" 'ln -s $CH/Sig/AI0 $D/FB/fft/IP/Input/Signal && cat $D/FB/fft/IP/Input/Signal/Name' 'AI0'
check "spectrum" 'f=$(echo $D/FB/fft/Sig/*Ampl*/data.csv); head -1 $f > /dev/null; sleep 2; tail -n 1 $f | tr "," "\n" | wc -l | tr -d " "' '[1-9]??*'
check "disconnect" 'rm $D/FB/fft/IP/Input/Signal && ls $D/FB/fft/IP/Input | grep -c Signal' '0'
check "remove the block" 'rmdir $D/FB/fft && ls $D/FB' ''
export SUM=$D/FB/sum
check "sum of two channels" 'mkdir $SUM && ln -s RefFBModuleSumReader $SUM/FunctionBlockType && ln -s $CH/Sig/AI0 $SUM/IP/SumPort_1/Signal && ln -s $AI/RefCh1/Sig/AI1 $SUM/IP/SumPort_2/Signal && sleep 1 && cat $SUM/Status' 'ComponentStatus: Ok'
check "remove the sum" 'rmdir $SUM && ls $D/FB' ''
check "add a device" 'mkdir $D/Dev/sim && ln -s daqref://device1 $D/Dev/sim/ConnectionString && ls $D/Dev && readlink $D/Dev/sim/ConnectionString' $'RefDev0\nsim\ndaqref://device1'
check "remove a device" 'rmdir $D/Dev/sim && ls $D/Dev' 'RefDev0'
