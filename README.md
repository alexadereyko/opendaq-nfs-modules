# opendaq-nfs-modules

An openDAQ server module that presents the device tree as files and folders over NFSv3. Components are directories,
properties are files, connections are symbolic links. The tree is mounted with the standard NFS client of Linux or
macOS and used with ordinary commands; the client needs no openDAQ.

```bash
mkdir -p ~/daq
mount_nfs -o vers=3,tcp,port=20490,mountport=20490,nolocks,sync <device>:/ ~/daq        # macOS, no sudo needed
sudo mount -t nfs -o vers=3,proto=tcp,port=20490,mountport=20490,mountproto=tcp,nolock,sync <device>:/ ~/daq   # Linux
```

There is no authentication: whoever reaches the port controls the device.

## What it can do

Read and set properties, watch signals:

```bash
cd ~/daq/Dev/RefDev0/IO/AI/RefCh0
cat props/Waveform                  # Sine
echo Rect > props/Waveform          # a rejected value fails the write: Invalid argument
tail -f Sig/AI0/data.csv            # live samples as time,value lines
```

Connect a remote openDAQ device: make a directory named after its ID, then link its connection string inside.
`rmdir` disconnects it.

```bash
mkdir ~/daq/Dev/RefDevSimulator
ln -s daq.nd://192.168.1.20 ~/daq/Dev/RefDevSimulator/ConnectionString
ls ~/daq/Dev/RefDevSimulator     # its whole tree: channels, signals, function blocks
rmdir ~/daq/Dev/RefDevSimulator
```

Download the logs of a device, remote ones included:

```bash
ls ~/daq/Dev/RefDevSimulator/Logs
cp ~/daq/Dev/RefDevSimulator/Logs/ref_device_simulator.log .
tail -f ~/daq/Dev/RefDevSimulator/Logs/ref_device_simulator.log
```

Function blocks are added the same way, and their inputs are connected with links:

```bash
mkdir ~/daq/FB/sum
ln -s RefFBModuleSumReader ~/daq/FB/sum/FunctionBlockType
ln -s ~/daq/Dev/RefDev0/IO/AI/RefCh0/Sig/AI0 ~/daq/FB/sum/IP/SumPort_1/Signal
```
