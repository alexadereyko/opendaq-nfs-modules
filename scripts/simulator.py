##
# The openDAQ simulator with logging: a copy of examples/applications/python/Integration Examples/simulator.py of the core
# (release-candidate/3.50), with the lines marked "Logging" added. The reference device is the root and gives the log of
# this process, so a client sees it under Logs/ of the device: Dev/RefDevSimulator/Logs/ in the NFS tree.
#
# python simulator.py [log file]   (needs the opendaq package of the matching core, from its Python wheel)
#
# As in the original: OPC UA and native servers with "mdns" discovery, serial number "sim01" and local ID "RefDevSimulator".
# Only one simulator should run at a time, as these must be unique.
##

import sys

import opendaq

log_file = sys.argv[1] if len(sys.argv) > 1 else 'ref_device_simulator.log'

config = opendaq.PropertyObject()
config.add_property(opendaq.StringProperty(opendaq.String(
    'Name'), opendaq.String('Reference device simulator'), opendaq.Boolean(True)))
config.add_property(opendaq.StringProperty(opendaq.String(
    'LocalId'), opendaq.String('RefDevSimulator'), opendaq.Boolean(True)))
config.add_property(opendaq.StringProperty(opendaq.String(
    'SerialNumber'), opendaq.String('sim01'), opendaq.Boolean(True)))
# Logging: the device gives the file, the logger of the instance writes it
config.add_property(opendaq.BoolProperty(opendaq.String(
    'EnableLogging'), opendaq.Boolean(True), opendaq.Boolean(True)))
config.add_property(opendaq.StringProperty(opendaq.String(
    'LoggingPath'), opendaq.String(log_file), opendaq.Boolean(True)))

# Create a new openDAQ(TM) instance builder
instance_builder = opendaq.InstanceBuilder()

# Add Mdns discovery service available for servers
instance_builder.add_discovery_server("mdns")

# Set reference device as a root
instance_builder.set_root_device('daqref.root://device0', config)

# Logging: into the file that the device gives, besides the console
instance_builder.add_logger_sink(opendaq.BasicFileLoggerSink(log_file))

# until instance builder factory gets updated
instance_builder.module_path = opendaq.OPENDAQ_MODULES_DIR

# Creating a new instance from builder
instance = instance_builder.build()

# Logging: write every line through, so that a reader sees a change at once and no line is cut in two
instance.context.logger.flush_on_level(opendaq.LogLevel.Info)

# Start an openDAQ OpcUa and native streaming servers
servers = instance.add_standard_servers()

# Enable discovery for all servers
for server in servers:
    server.enable_discovery()

print('ready', flush=True)
input('Press "Enter" to exit the application ...')
