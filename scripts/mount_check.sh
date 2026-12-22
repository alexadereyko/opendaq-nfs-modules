#!/bin/bash
# The module against the kernel NFS client: the reference device is read, configured and rewired with shell commands
build=${1:-release}; port=${2:-20490}; dir=/mnt/daq-$port; log=/tmp/nfs_server_app-$port.log; failed=0
# The server runs in a directory of its own: relative paths such as the log of the reference device end up there
work=$(mktemp -d) remote=$(mktemp -d) native=$((7420 + port - 20490))
(cd $work && exec /build/$build/bin/nfs_server_app $port) > $log 2>&1 & server=$!
# A second instance to add as a remote device, with the log of its process
(cd $remote && exec /build/$build/bin/remote_device_app $native bench) > $remote/out.txt 2>&1 & far=$!
trap 'umount -l $dir 2>/dev/null; kill $server $far 2>/dev/null; wait $server $far 2>/dev/null; rm -rf $work $remote' EXIT
for _ in $(seq 100); do grep -q ready $log && grep -q ready $remote/out.txt && break; sleep 0.1; done
mkdir -p $dir
timeout 15 mount -t nfs -o vers=3,proto=tcp,port=$port,mountport=$port,mountproto=tcp,nolock,soft,timeo=50,retrans=1,actimeo=0,sync 127.0.0.1:/ $dir || { cat $log; exit 1; }
# The Rust tail of Ubuntu 26.04 waits for inotify events, which NFS does not have, so GNU tail is used
export TAIL=$(command -v gnutail || echo tail)
export SCRIPTS=$(dirname "$(realpath "$0")") WORK=$work NATIVE=$native D=$dir AI=$dir/Dev/RefDev0/IO/AI CH=$dir/Dev/RefDev0/IO/AI/RefCh0
check() { local got; got=$(timeout 15 bash -c "$2" 2>&1); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: got '${got:0:300}', expected '$3'"; failed=1; fi; }

check "tree" 'ls $D' $'Active\nAvailableFunctionBlockTypes\nDescription\nDev\nFB\nIO\nLogs\nName*'
check "whole tree is readable" 'find $D -type f ! -name data.csv -exec cat {} + > /dev/null && echo fine' 'fine'
check "a signal" 'ls $CH/Sig/AI0' $'Active\nDescription\nDescriptor\nDomainSignal\nLastValue\nName\ndata.csv'
check "property" 'cat $CH/props/Waveform' 'Sine'
check "set a selection by name" 'echo Rect > $CH/props/Waveform; cat $CH/props/Waveform' 'Rect'
check "set a number" 'echo 2.5 > $CH/props/Amplitude; cat $CH/props/Amplitude' '2.5'
check "wrong value" 'echo Nonsense > $CH/props/Waveform && echo accepted' '*Invalid argument*'
check "value is unchanged" 'cat $CH/props/Waveform' 'Rect'
check "attribute" 'echo Left > $CH/Name; cat $CH/Name; echo RefCh0 > $CH/Name' 'Left'
check "wrong attribute" 'echo maybe > $CH/Active && echo accepted' '*Invalid argument*'
check "descriptor is JSON with the unit" 'python3 -c "import json, sys; print(json.load(sys.stdin)[\"unit\"][\"symbol\"])" < $CH/Sig/AI0/Descriptor' 'V'
check "domain signal" 'readlink $CH/Sig/AI0/DomainSignal; grep -c 1970-01-01 $CH/Sig/AI0/DomainSignal/Descriptor' $'../AI0Time\n1'
check "last value" 'cat $CH/Sig/AI0/LastValue' '*[0-9]*'
check "cat ends" 'cat $CH/Sig/AI0/data.csv | head -1' '20??-??-??T??:??:??.?????????,*[0-9]*'
check "tail -f is live, 1 kHz for 5 s" 'n=$(timeout 5 $TAIL -n 0 -f $CH/Sig/AI0/data.csv | wc -l); (( n > 3000 && n < 6000 )) && echo fine || echo $n lines' 'fine'
check "no gaps in time" 'cat $CH/Sig/AI0/data.csv | python3 -c "
import sys
t = [int(l[17:19]) * 10**9 + int(l[20:29]) for l in sys.stdin]
bad = sum((b - a) % (60 * 10**9) != 10**6 for a, b in zip(t, t[1:]))
print(\"fine\" if len(t) > 1000 and not bad else (len(t), bad))"' 'fine'
check "ls during a stream" '(timeout 3 $TAIL -f $CH/Sig/AI0/data.csv > /dev/null &) ; sleep 1; s=$(date +%s%N); ls -lR $D/Dev > /dev/null; e=$(( ($(date +%s%N) - s) / 1000000 )); (( e < 1500 )) && echo fine || echo $e ms' 'fine'
check "two signals joined by time" 'A=$CH/Sig/AI0/data.csv; B=$AI/RefCh1/Sig/AI1/data.csv; head -1 $A $B > /dev/null; sleep 1; LC_ALL=C join -t, <(cat $A) <(cat $B) | tail -n 1' '20*,*[0-9],*[0-9]'
check "block types" 'grep -c RefFBModule $D/AvailableFunctionBlockTypes' '[1-9]*'
check "a draft" 'mkdir $D/FB/fft && ls $D/FB && ls $D/FB/fft | wc -l' $'fft\n0'
check "a link makes it a block" 'ln -s RefFBModuleFFT $D/FB/fft/FunctionBlockType && ls $D/FB/fft/IP && readlink $D/FB/fft/FunctionBlockType' $'Input\nRefFBModuleFFT'
check "unknown block type" 'mkdir $D/FB/bad; ln -s Nonsense $D/FB/bad/FunctionBlockType; rmdir $D/FB/bad' '*Invalid*'
check "free port" 'ls $D/FB/fft/IP/Input' $'Active\nDescription\nName*'
check "connect by an absolute path" 'ln -s $CH/Sig/AI0 $D/FB/fft/IP/Input/Signal && cat $D/FB/fft/IP/Input/Signal/Name' 'AI0'
check "spectrum" 'sleep 2; f=$D/FB/fft/Sig/FFT_Ampl/data.csv; head -1 $f > /dev/null; sleep 2; tail -n 1 $f | tr "," "\n" | wc -l' '[1-9]??*'
check "disconnect" 'rm $D/FB/fft/IP/Input/Signal && ls $D/FB/fft/IP/Input | grep -c Signal' '0'
check "connect by a relative path" 'cd $D/FB/fft/IP/Input; ln -s ../../../../Dev/RefDev0/IO/AI/RefCh1/Sig/AI1 Signal && cat Signal/Name' 'AI1'
check "remove a block" 'rmdir $D/FB/fft && ls $D/FB' ''

# MultiReader2 at work: the sum of two channels, one of which changes its rate
export SUM=$D/FB/sum
check "add a sum" 'mkdir $SUM && ln -s RefFBModuleSumReader $SUM/FunctionBlockType && ls $SUM/IP && cat $SUM/Status' $'SumPort_1\nComponentStatus: Warning: No signals connected!'
check "a new port for each signal" 'ln -s $CH/Sig/AI0 $SUM/IP/SumPort_1/Signal && ln -s $AI/RefCh1/Sig/AI1 $SUM/IP/SumPort_2/Signal && ls $SUM/IP' $'SumPort_1\nSumPort_2\nSumPort_3'
check "the sum is right in every row" 'echo 20 > $AI/RefCh1/props/Frequency; sleep 1; f="$CH/Sig/AI0/data.csv $AI/RefCh1/Sig/AI1/data.csv $SUM/Sig/Sum/data.csv"; head -1 $f > /dev/null; sleep 2; python3 $SCRIPTS/check_sum.py $f' 'fine'
check "another rate is reported" 'echo false > $AI/RefCh1/props/UseGlobalSampleRate; echo 500 > $AI/RefCh1/props/SampleRate; sleep 2; cat $SUM/Status' '*Warning: SumPort_2:*rate differs*'
check "the block recovers" 'echo true > $AI/RefCh1/props/UseGlobalSampleRate; sleep 3; cat $SUM/Status' 'ComponentStatus: Ok'
check "remove the sum" 'rmdir $SUM && ls $D/FB' ''
check "no logs until logging is on" 'ls $D/Dev/RefDev0/Logs | wc -l' '0'
check "the log of a device" 'printf "one\ntwo\n" > $WORK/ref_device_simulator.log; echo true > $D/Dev/RefDev0/props/EnableLogging; ls $D/Dev/RefDev0/Logs; tail -n 1 $D/Dev/RefDev0/Logs/ref_device_simulator.log' $'ref_device_simulator.log\ntwo'
check "logs are read-only" 'echo x > $D/Dev/RefDev0/Logs/ref_device_simulator.log' '*ermission denied*'
check "a remote device must be named as it calls itself" 'mkdir $D/Dev/far; ln -s daq.nd://127.0.0.1:$NATIVE $D/Dev/far/ConnectionString; rmdir $D/Dev/far' '*Invalid*'
check "add a remote device" 'mkdir $D/Dev/bench && ln -s daq.nd://127.0.0.1:$NATIVE $D/Dev/bench/ConnectionString && ls $D/Dev/bench/Dev' 'RefDev0'
check "its samples" 'head -1 $D/Dev/bench/Dev/RefDev0/IO/AI/RefCh0/Sig/AI0/data.csv' '20??-*,*[0-9]*'
check "a change shows in its log" 'echo 7 > $D/Dev/bench/Dev/RefDev0/IO/AI/RefCh0/props/Frequency; sleep 0.5; grep -c "Frequency 7" $D/Dev/bench/Dev/RefDev0/Logs/ref_device_simulator.log' '[1-9]*'
check "remove the remote device" 'rmdir $D/Dev/bench && ls $D/Dev' 'RefDev0'
check "add a device" 'mkdir $D/Dev/sim && ln -s daqref://device1 $D/Dev/sim/ConnectionString && ls $D/Dev && readlink $D/Dev/sim/ConnectionString' $'RefDev0\nsim\ndaqref://device1'
check "remove a device" 'rmdir $D/Dev/sim && ls $D/Dev' 'RefDev0'
timeout 10 umount $dir || failed=1
kill $server; ( sleep 10; kill -9 $server 2>/dev/null && echo "FAIL  the server did not stop" ) & wait $server; code=$?
[[ $code == 0 ]] && echo "ok    clean exit" || { echo "FAIL  exit code $code"; failed=1; }
grep -v ready $log | cut -c1-250 | sort | uniq -c | sort -rn | head -12
exit $failed
