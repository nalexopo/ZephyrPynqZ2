PYNQ-Z2 audio codec (ADAU1761)
##############################

Loops line-in back to the headphone output. Set ``TEST_TONE`` to 1 in
``src/main.c`` to play a 1 kHz square wave instead.

The codec is wired only to the PL, so this needs a bitstream with the audio
path. Control is I2C (address 0x3B, PS I2C1 through EMIO), samples are I2S
(PYNQ ``audio_codec_ctrl`` IP), and the codec needs a 10 MHz clock.

Vivado
******

#. Add ``boards/ip`` from https://github.com/Xilinx/PYNQ as an IP repository.
#. PS7: enable I2C1 on EMIO, FCLK_CLK0 at 100 MHz and M_AXI_GP0.
#. Connect ``audio_codec_ctrl`` to M_AXI_GP0, clocked by FCLK_CLK0, at address
   0x43C00000 (also set in ``boards/pynqz2.overlay``).
#. Add a Clocking Wizard: FCLK_CLK0 in, 10 MHz out to ``audio_clk_10MHz``.
#. Make the ports external with the names used in ``hw/audio.xdc`` and add that
   file to the project, alongside the existing GPIO constraints.
#. Generate the bitstream, export the XSA and rebuild the FSBL. The FSBL
   enables the I2C1 and FCLK0 clocks, so a new bitstream alone is not enough.
#. Copy both to ``boards/tul/pynqz2/support/`` as ``design_1_wrapper.bit`` and
   ``fsbl.elf``.

Building
********

From the repository root:

.. code-block:: console

   west build -b pynqz2 audio-codec -DBOARD_ROOT=$(pwd) -p always

Troubleshooting
***************

``Codec does not answer on I2C``
   EMIO pins, wrong bitstream, or an FSBL without I2C1 enabled.

``Codec PLL did not lock``
   No 10 MHz clock on pin U5.

Hang or data abort after ``Codec ready``
   I2S IP address or FCLK_CLK0.
