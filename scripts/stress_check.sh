#!/bin/bash
# Parallel clients, blocks that disappear while they are read, and a server stopped under load: stress_check.sh [build] [port] [seconds]
build=${1:-release}; port=${2:-20495}; seconds=${3:-15}; dir=/mnt/stress-$port; log=/tmp/stress-$port.log; failed=0
opts=vers=3,proto=tcp,port=$port,mountport=$port,mountproto=tcp,nolock,soft,timeo=50,retrans=1,actimeo=0,sync,nosharecache
/build/$build/bin/nfs_server_app $port > $log 2>&1 & server=$!
trap 'umount -l $dir/a $dir/b 2>/dev/null; kill -9 $server 2>/dev/null' EXIT
for _ in $(seq 300); do grep -q ready $log && break; sleep 0.1; done
for m in a b; do mkdir -p $dir/$m; timeout 30 mount -t nfs -o $opts 127.0.0.1:/ $dir/$m || { tail -20 $log; exit 1; }; done
ch=Dev/RefDev0/IO/AI/RefCh0
end=$((SECONDS + seconds))
repeat() { local n=0; while (( SECONDS < end )); do timeout 10 bash -c "$2" > /dev/null 2>&1; n=$((n + 1)); done; echo "      $1: $n rounds"; }
export D=$dir
jobs_=()
for m in a b; do
  repeat "$m walks the tree" "find $dir/$m -type f ! -name data.csv -exec cat {} +" & jobs_+=($!)
  repeat "$m reads samples" "cat $dir/$m/Dev/RefDev0/IO/AI/*/Sig/*/data.csv" & jobs_+=($!)
  repeat "$m writes a property" "echo 1.5 > $dir/$m/$ch/props/Amplitude; echo 2.5 > $dir/$m/$ch/props/Amplitude" & jobs_+=($!)
  fb=$dir/$m/FB/stats_$m
  repeat "$m adds and removes a block" "mkdir $fb; ln -s RefFBModuleStatistics $fb/FunctionBlockType; ln -s $dir/$m/$ch/Sig/AI0 $fb/IP/\$(ls $fb/IP)/Signal; sleep 0.2; cat $fb/Sig/*/data.csv & cat $fb/Sig/*/LastValue & sleep 0.1; rmdir $fb; wait" & jobs_+=($!)
done
wait "${jobs_[@]}"
kill -0 $server 2>/dev/null && echo "ok    the server is alive" || { echo "FAIL  the server died"; failed=1; }
[[ $(timeout 15 ls $dir/a/FB) == "" ]] && echo "ok    no blocks are left" || { echo "FAIL  blocks are left: $(timeout 15 ls $dir/a/FB)"; failed=1; }
got=$(timeout 15 cat $dir/b/$ch/props/Amplitude); [[ $got == 2.5 ]] && echo "ok    the property holds the last value" || { echo "FAIL  Amplitude is '$got'"; failed=1; }

(timeout 15 find $dir/a -type f -exec cat {} + > /dev/null 2>&1) & load=$!
sleep 0.5; started=$SECONDS; kill $server
( sleep 20; kill -9 $server 2>/dev/null ) & guard=$!
wait $server; code=$?; kill $guard 2>/dev/null
[[ $code == 0 ]] && echo "ok    stopped under load in $((SECONDS - started)) s" || { echo "FAIL  exit code $code"; failed=1; }
umount -l $dir/a $dir/b; wait $load
echo "      threads or memory reports: $(grep -cE 'WARNING: ThreadSanitizer|ERROR: (Address|Leak)Sanitizer' $log)"
exit $failed
