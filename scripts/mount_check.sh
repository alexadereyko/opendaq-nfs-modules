#!/bin/bash
# The module against the kernel NFS client: the reference device is read, configured and rewired with shell commands
build=${1:-release}; port=${2:-20490}; dir=/mnt/daq-$port; log=/tmp/nfs_server_app-$port.log; failed=0
/build/$build/bin/nfs_server_app $port > $log 2>&1 & server=$!
trap 'umount -l $dir 2>/dev/null; kill $server 2>/dev/null; wait $server 2>/dev/null' EXIT
for _ in $(seq 100); do grep -q ready $log && break; sleep 0.1; done
mkdir -p $dir
timeout 15 mount -t nfs -o vers=3,proto=tcp,port=$port,mountport=$port,mountproto=tcp,nolock,soft,timeo=50,retrans=1,actimeo=0,sync 127.0.0.1:/ $dir || { cat $log; exit 1; }
# The Rust tail of Ubuntu 26.04 waits for inotify events, which NFS does not have, so GNU tail is used
export TAIL=$(command -v gnutail || echo tail)
export D=$dir CH=$dir/Dev/RefDev0/IO/AI/RefCh0
check() { local got; got=$(timeout 15 bash -c "$2" 2>&1); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: got '${got:0:300}', expected '$3'"; failed=1; fi; }

check "tree" 'ls $D' $'Dev\nFB\nIO*Srv*data.csv*'
check "whole tree is readable" 'find $D -type f ! -name "data.*" -exec cat {} + > /dev/null && echo fine' 'fine'
check "property" 'cat $CH/props/Waveform' 'Sine'
check "set a selection by name" 'echo Rect > $CH/props/Waveform; cat $CH/props/Waveform' 'Rect'
check "set a number" 'echo 2.5 > $CH/props/Amplitude; cat $CH/props/Amplitude' '2.5'
check "wrong value" 'echo Nonsense > $CH/props/Waveform && echo accepted' '*Invalid*'
check "value is unchanged" 'cat $CH/props/Waveform' 'Rect'
check "unit" 'cat $CH/Sig/AI0/unit' 'V'
check "last value" 'sleep 1; cat $CH/Sig/AI0/last' '*[0-9]*'
check "descriptor is JSON" 'python3 -m json.tool < $CH/Sig/AI0/descriptor.json | grep -c AI0' '1'
check "domain signal link" 'readlink $CH/Sig/AI0/time; cat $CH/Sig/AI0/time/unit' $'../AI0Time\ns'
check "cat ends" 'cat $CH/Sig/AI0/data.csv | head -1' '20??-??-??T??:??:??.?????????,*[0-9]*'
check "tail -f is live, 1 kHz for 5 s" 'n=$(timeout 5 $TAIL -n 0 -f $CH/Sig/AI0/data.csv | wc -l); (( n > 3000 && n < 6000 )) && echo fine || echo $n lines' 'fine'
check "no gaps in time" 'head -1 $CH/Sig/AI0/data.xy > /dev/null; sleep 2; cat $CH/Sig/AI0/data.xy | awk "NR > 1 && (\$1 - p < 0.0009 || \$1 - p > 0.0011) { bad++ } { p = \$1 } END { print (NR > 1000 && !bad) ? \"fine\" : NR \" lines, \" bad \" gaps\" }"' 'fine'
check "ls during a stream" '(timeout 3 $TAIL -f $CH/Sig/AI0/data.csv > /dev/null &) ; sleep 1; s=$(date +%s%N); ls -lR $D/Dev > /dev/null; e=$(( ($(date +%s%N) - s) / 1000000 )); (( e < 1500 )) && echo fine || echo $e ms' 'fine'
check "table of a device" 'head -1 $D/Dev/RefDev0/data.csv; sleep 1; tail -n 1 $D/Dev/RefDev0/data.csv' $'time,RefCh0/AI0,RefCh1/AI1\n20*,*[0-9],*[0-9]'
check "table of all devices" 'head -1 $D/data.csv' 'time,RefCh0/AI0,RefCh1/AI1'
check "a channel of another rate is left out" 'echo false > $D/Dev/RefDev0/IO/AI/RefCh1/props/UseGlobalSampleRate; echo 500 > $D/Dev/RefDev0/IO/AI/RefCh1/props/SampleRate; sleep 2; tail -n 1 $D/Dev/RefDev0/data.csv' '20*,*[0-9],'
check "the other channel goes on" 'timeout 3 $TAIL -n 0 -f $D/Dev/RefDev0/data.csv | grep -c ",$"' '[1-9]???'
check "the channel comes back" 'echo true > $D/Dev/RefDev0/IO/AI/RefCh1/props/UseGlobalSampleRate; sleep 3; tail -n 1 $D/Dev/RefDev0/data.csv' '20*,*[0-9],*[0-9]'
check "add a block" 'mkdir $D/FB/RefFBModuleFFT && ls $D/FB' 'RefFBModuleFFT'
check "add a block with a suffix" 'mkdir $D/FB/RefFBModuleStatistics_rms && ls $D/FB' $'RefFBModuleFFT\nRefFBModuleStatistics_rms'
check "unknown block type" 'mkdir $D/FB/Nonsense' '*Invalid*'
check "free port" 'cat $D/FB/RefFBModuleFFT/IP/.ports' '* free'
check "connect by an absolute path" 'p=$(cut -d" " -f1 $D/FB/RefFBModuleFFT/IP/.ports); ln -s $CH/Sig/AI0 $D/FB/RefFBModuleFFT/IP/$p && cat $D/FB/RefFBModuleFFT/IP/$p/unit' 'V'
check "spectrum" 'head -1 $D/FB/RefFBModuleFFT/Sig/*Ampl*/data.csv > /dev/null; sleep 2; tail -n 1 $D/FB/RefFBModuleFFT/Sig/*Ampl*/data.csv | tr "," "\n" | wc -l' '[1-9]*'
check "spectrum is live" 'timeout 4 $TAIL -n 0 -f $D/FB/RefFBModuleFFT/Sig/*Ampl*/data.csv | wc -l' '[1-9]*'
check "disconnect" 'rm $D/FB/RefFBModuleFFT/IP/* && cat $D/FB/RefFBModuleFFT/IP/.ports' '* free'
check "connect by a relative path" 'cd $D/FB/RefFBModuleFFT/IP; ln -s ../../../Dev/RefDev0/IO/AI/RefCh1/Sig/AI1 $(cut -d" " -f1 .ports) && cat .ports' '* connected'
check "remove blocks" 'rmdir $D/FB/RefFBModuleFFT $D/FB/RefFBModuleStatistics_rms && ls $D/FB' ''
check "devices cannot be removed" 'rmdir $D/Dev/RefDev0' '*denied*'
timeout 10 umount $dir || failed=1
kill $server; ( sleep 10; kill -9 $server 2>/dev/null && echo "FAIL  the server did not stop" ) & wait $server; code=$?
[[ $code == 0 ]] && echo "ok    clean exit" || { echo "FAIL  exit code $code"; failed=1; }
grep -v ready $log | cut -c1-250 | sort | uniq -c | sort -rn | head -12
exit $failed
