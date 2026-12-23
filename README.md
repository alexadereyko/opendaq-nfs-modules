# opendaq-nfs-modules

An openDAQ server module that presents the device tree as files and folders over NFSv3. Components are directories,
properties and attributes are files, connections are symbolic links. Everything is reached with ordinary commands: `cat`,
`echo`, `tail -f`, `mkdir`, `ln -s`. The client needs no openDAQ, only the NFS client of its operating system; Linux and
macOS mount the tree with their standard clients.

There is no authentication: **whoever reaches the port controls the device.** That is why the server listens on
`127.0.0.1` only by default.

## Running

```bash
docker compose build && docker compose up -d
docker compose exec dev scripts/build.sh
docker compose exec dev /build/release/bin/nfs_server_app      # simulator daqref://device0, port 20490
```

In another terminal, inside the container (`docker compose exec dev bash`):

```bash
mkdir -p /mnt/daq
mount -t nfs -o vers=3,proto=tcp,port=20490,mountport=20490,mountproto=tcp,nolock,soft,actimeo=0,sync 127.0.0.1:/ /mnt/daq
```

To mount on macOS, the server must listen on all addresses of the container (`nfs_server_app 20490 0.0.0.0`); outside
the container the port is open on `127.0.0.1` of the Mac only. No `sudo` is needed for a directory of your own:

```bash
mkdir -p ~/daq
mount_nfs -o vers=3,tcp,port=20490,mountport=20490,nolocks,soft,intr,timeo=50,retrans=2,actimeo=0,sync 127.0.0.1:/ ~/daq
umount ~/daq        # before the server stops
```

`sync` is required: without it `echo` doesn't learn that a value was rejected.

There is no portmapper, so the ports must be given explicitly. The Finder (`nfs://host:port/`) drops the port and asks
the portmapper, so it can't mount the tree.

In your own application: `instance.addServer("OpenDAQNFS", config)`, with the configuration properties `Port` and
`BindAddress`.

Finding the tree without knowing the port:
- **An openDAQ client** connected to the device over native or OPC UA sees the `OpenDAQNFS` server capability in
  `getInfo().getServerCapabilities()`, with the connection string `nfs://address:port/` (MOUNT on the same port). The
  address is filled in by this module on the client side, so it must be loaded there too.
- **mDNS**: after `server.enableDiscovery()` (on in `nfs_server_app`) the server announces a plain `_nfs._tcp` service
  with `path=/`, seen by `dns-sd -B _nfs._tcp` and `avahi-browse`. A server on `127.0.0.1` is not announced.

## What you can do

```bash
cd /mnt/daq/Dev/RefDev0/IO/AI/RefCh0
cat props/Waveform                          # Sine
echo Rect > props/Waveform                  # select by name or by number
echo Nonsense > props/Waveform              # write error: Invalid argument
echo false > Active                         # turn the channel off
tail -f Sig/AI0/data.csv                    # live data
```

Demo: a graph from the terminal. The `RefFBModuleSumReader` block adds signals, with a MultiReader2 inside.

```bash
cat /mnt/daq/AvailableFunctionBlockTypes
AI=/mnt/daq/Dev/RefDev0/IO/AI
cd /mnt/daq/FB
mkdir sum                                   # a draft: the directory exists, the block doesn't yet
cd sum
ln -s RefFBModuleSumReader FunctionBlockType    # now it is a block with the ID sum
ln -s $AI/RefCh0/Sig/AI0 IP/SumPort_1/Signal
ln -s $AI/RefCh1/Sig/AI1 IP/SumPort_2/Signal    # the second input appeared once the first was connected
tail -f Sig/Sum/data.csv

echo false > $AI/RefCh1/props/UseGlobalSampleRate
echo 500 > $AI/RefCh1/props/SampleRate
cat Status                                  # Warning: SumPort_2: … sampling rate differs from the main input's
echo true > $AI/RefCh1/props/UseGlobalSampleRate    # the block recovers by itself

rm IP/SumPort_2/Signal                      # disconnect
rmdir ../sum
```

A device is added the same way, with a link to its connection string. openDAQ names a remote device after the ID of the
root of its instance, so the directory must have that name; otherwise `ln` answers `Invalid argument` and the server log
gives the right name.

```bash
mkdir /mnt/daq/Dev/sim
ln -s daqref://device1 /mnt/daq/Dev/sim/ConnectionString
rmdir /mnt/daq/Dev/sim
```

Demo: a remote device and its log. [scripts/simulator.py](scripts/simulator.py) is the openDAQ simulator from the core
examples (`simulator.py`; the openDAQ Python package of the same release is installed in the image) with logging added. Its root is a
reference device with the ID `RefDevSimulator` that gives the log of its process, plus native and OPC UA servers with
discovery. It can run on another machine; here it runs in the same container. The directory is named after the ID of the
simulator.

```bash
docker compose exec -d dev bash -c 'mkdir -p /tmp/sim && cd /tmp/sim && tail -f /dev/null | /opt/pyopendaq/bin/python /work/scripts/simulator.py'
mkdir /mnt/daq/Dev/RefDevSimulator
ln -s daq.nd://127.0.0.1 /mnt/daq/Dev/RefDevSimulator/ConnectionString
S=/mnt/daq/Dev/RefDevSimulator
tail -f $S/IO/AI/RefCh0/Sig/AI0/data.csv            # data from the "remote" machine
echo 7 > $S/IO/AI/RefCh0/props/Frequency
grep Frequency $S/Logs/ref_device_simulator.log | tail -1   # … Frequency 7 …: the change in the simulator's log
tail $S/Logs/ref_device_simulator.log               # client connections and whatever else its process logs
rmdir $S
```

The reference channel doesn't log its properties on every change: there is no line after `Waveform`, there is one after
`Frequency`. The checks (`mount_check.sh`) run [examples/remote_device_app.cpp](examples/remote_device_app.cpp) instead
of the simulator: the same in C++, without Python.

Several signals as one table, without the server's help:

```bash
LC_ALL=C join -t, <(tail -n 0 -f $AI/RefCh0/Sig/AI0/data.csv) <(tail -n 0 -f $AI/RefCh1/Sig/AI1/data.csv)
```

## The tree

A directory is an openDAQ component, and its path is its global ID. The file names come from openDAQ.

| Path | What it is |
|---|---|
| `<component>/Name`, `Description`, `Active` | Attributes, writable |
| `<component>/Status` | The status, if the component reports one |
| `<component>/props/<name>` | A property; a nested object is a directory |
| `<signal>/Descriptor`, `LastValue` | The descriptor in openDAQ JSON, the last value |
| `<signal>/DomainSignal` | A link to the time signal |
| `<port>/Signal` | A link to the connected signal |
| `<device or block>/AvailableFunctionBlockTypes` | Which blocks can be added in `FB/` |
| `<block>/FunctionBlockType` | A link to the ID of the type the block was made from |
| `<device>/ConnectionString` | A link to the connection string |
| `<device>/Logs/<name>` | The log files the device gives (`getLog`), read-only. The files are where the device runs, remote ones included |

A component is added in two steps: `mkdir` in `FB/` or `Dev/` makes a draft, and the `FunctionBlockType` or
`ConnectionString` link in it adds a component whose ID is the name of the directory. `rmdir` removes the component or
the draft. Only the server knows about drafts: they are not in the openDAQ configuration and are gone after a restart.
Answering `ln -s FB/<name>` with a directory right away is not possible: Linux up to 7.2 puts the link text in the cache
of the new inode, and if that is a directory the kernel crashes.

Only three names are made up: `props/`, so that properties don't mix with components; `Logs/`, because openDAQ has no
folder for log files; and `data.csv`, the samples of a signal as `time,value` lines. Folders (`IO`, `FB`, `Sig`…) have no
files of their own.

`data.csv` behaves like a log. Recording starts when the file is opened; `cat` prints what has accumulated and exits,
`tail -f` follows. After 30 s without reads the log is dropped; at 64 MiB it starts over.

In Ubuntu 26.04 `tail` comes from uutils and waits for inotify events, which NFS doesn't have. Use `gnutail -f` or
`tail --use-polling -f`.

## Layout

- `shared/libraries/nfs` — the protocol: XDR, RPC, MOUNT and NFSv3 over an abstract tree (`vfs.h`). Doesn't depend on
  openDAQ.
- `modules/nfs_server_module` — the module: `component_nodes` builds the tree, `property_nodes` handles properties,
  `sample_logs` and `signal_source` handle data.
- `examples/nfs_server_app.cpp` — an application with the server; `examples/remote_device_app.cpp` — a remote device for
  the checks.

## Checks

```bash
docker compose exec dev bash -c '/build/release/bin/test_nfs && /build/release/bin/test_nfs_server_module'
docker compose exec dev scripts/mount_check.sh          # the scenario above through the Linux kernel client
scripts/mac_check.sh ~/daq                              # the same on macOS, with the tree already mounted
docker compose exec dev scripts/stress_check.sh         # parallel clients and stopping under load
docker compose exec dev scripts/build.sh asan -DDAQMODULES_NFS_SANITIZER=address   # then stress_check.sh asan

# Without the kernel NFS client: a libnfs client, one command per line on stdin
docker compose exec -T dev bash -c 'gcc -O1 -o /tmp/nfsop scripts/nfsop.c -lnfs && printf "ls /Dev\n" | /tmp/nfsop 20490'
```

## Updating the core

The image installs the openDAQ core and its Python package from a GitHub release of
[openDAQ](https://github.com/openDAQ/openDAQ/releases), currently `v3.49.0-rc`, the 3.50 release candidate. No login is
needed. To move to another release, change the `ARG`s at the top of the `Dockerfile`: the tag, the version in the file
names, and the SHA-256 of the two files, which the release page lists for each asset:

```bash
gh release view <tag> -R openDAQ/openDAQ --json assets -q '.assets[] | select(.name|test("x86_64-linux|wheels-linux")) | "\(.name) \(.digest)"'
```

## Limitations

1. No access control: openDAQ authentication, a read-only mode or an allow list of clients are still to come.
2. Tested with reference devices and openDAQ devices connected over native; not yet with hardware, where reading a
   property may go over the network.
3. The server is built and tested on Linux only. The protocol library is written on POSIX sockets, so it doesn't build
   on Windows. Clients are tested on Linux and macOS; Windows has no NFS client in its Home editions.
4. No portmapper: clients must be given the port, so the Finder can't mount the tree by itself.
