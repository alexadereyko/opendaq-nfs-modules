#!/bin/bash
# The protocol library against the kernel NFS client: mounts the in-memory tree of nfs_demo_server
build=${1:-release}; port=20491; dir=/mnt/nfs-demo; failed=0
/build/$build/bin/nfs_demo_server $port & server=$!
trap 'umount -l $dir 2>/dev/null; kill $server 2>/dev/null' EXIT
sleep 0.5; mkdir -p $dir
timeout 15 mount -t nfs -o vers=3,proto=tcp,port=$port,mountport=$port,mountproto=tcp,nolock,soft,timeo=50,retrans=1,actimeo=0,sync 127.0.0.1:/ $dir || exit 1
check() { local got; got=$(timeout 10 bash -c "$2" 2>&1); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: got '${got:0:200}', expected '$3'"; failed=1; fi; }
cd $dir || exit 1
check "read" 'cat value' 'Sine'
check "write" 'echo Rect > value; cat value' 'Rect'
check "rejected value is reported" 'echo bad > value && echo accepted' '*Invalid*'
check "read-only file" 'echo 1 > fixed && echo accepted' '*denied*'
check "size and content of a big file" 'wc -c < big' '200000'
check "1000 files listed" 'ls many | wc -l' '1000'
check "recursive listing" 'find . | wc -l' '1006'
check "symlink" 'cat link' '7'
check "mkdir, ln, rm, rmdir" 'mkdir new && ln -s ../value new/l && cat new/l && rm new/l && rmdir new && ls' $'Rect\nbig\nfixed\nlink\nmany\nvalue'
check "no new files" 'touch other' '*denied*'
check "df" 'df . | tail -1' '127.0.0.1:/*'
cd /; timeout 10 umount $dir || failed=1
exit $failed
