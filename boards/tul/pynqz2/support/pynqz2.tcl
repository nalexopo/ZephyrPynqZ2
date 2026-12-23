# Connect to target and select CPU 0
connect
targets -set -nocase -filter {name =~ "ARM*#0"}

# Reset the system cleanly first
puts "Resetting system..."
rst -system
after 500

#in order for qspifsbl.elf to work you need to add this in fsbl.h 
#   #ifndef XPAR_PS7_QSPI_LINEAR_0_S_AXI_BASEADDR
#   #define XPAR_PS7_QSPI_LINEAR_0_S_AXI_BASEADDR XPAR_PS7_QSPI_LINEAR_0_BASEADDRESS
#   #endif
puts "Loading FSBL..."
dow /home/nalexopo/ZephyrWorkspace/Scratch/boards/tul/pynqz2/support/fsbl.elf
con
after 3000
stop

# Program the PL. In JTAG boot mode the FSBL does not do this, and without it
# the EMIO GPIOs (LEDs, buttons, switches) are not connected to any pin.
# Put the .bit (from the XSA or <proj>.runs/impl_1/) next to this script
# (the first *.bit found is used), or point PYNQZ2_BIT at it.
set support_dir [file dirname [file normalize [info script]]]
if {[info exists ::env(PYNQZ2_BIT)]} {
    set bitfile $::env(PYNQZ2_BIT)
} else {
    set bitfile [lindex [lsort [glob -nocomplain -directory $support_dir *.bit]] 0]
}
if {$bitfile ne "" && [file exists $bitfile]} {
    puts "Programming PL with $bitfile..."
    fpga -file $bitfile
    # ps7_post_config equivalent: unlock SLCR, enable all PS<->PL level
    # shifters, release the FPGA resets, lock SLCR again.
    targets -set -nocase -filter {name =~ "ARM*#0"}
    mwr 0xF8000008 0x0000DF0D
    mwr 0xF8000900 0x0000000F
    mwr 0xF8000240 0x00000000
    mwr 0xF8000004 0x0000767B
} else {
    puts "WARNING: $bitfile not found, PL left unprogrammed (no EMIO GPIO)"
}

# Load your compiled Zephyr binary into DDR memory
puts "Loading Zephyr OS..."
dow -data /home/nalexopo/ZephyrWorkspace/Scratch/build/zephyr/zephyr.bin 0x00100000

rwr pc 0x00100000
# Start execution of Zephyr
puts "Booting Zephyr!"
con
