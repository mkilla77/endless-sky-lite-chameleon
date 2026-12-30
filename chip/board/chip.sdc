# Timing constraints of the whole chip. SDRAM: the slowest values of every grade of the Winbond W9825G6KH (data sheet A04, p. 15), the likely part on
# the board: tAC 6.0 (CAS 2; at CAS 3 at most 5.4), tOH 3.0, tIS 1.5, tIH 1.0 ns, with up to 0.2 ns of difference between the board's traces (assumed).
# CAS 3 gives the data one clock later, counted from the same edges, so these lines serve both.
create_clock -name clk50 -period 20 [get_ports clk50m]
derive_pll_clocks
derive_clock_uncertainty
set P "pll|p|auto_generated|pll1|clk"
create_generated_clock -name ram -source [get_pins "${P}\[3\]"] [get_ports ram_clk]
set_clock_groups -asynchronous -group [get_clocks "${P}\[0\]"] -group [get_clocks "${P}\[1\] ${P}\[3\] ram"] -group [get_clocks "${P}\[2\]"]
set ro [get_ports {ram_d[*] ram_a[*] ram_ldqm ram_udqm ram_we ram_cas ram_ras ram_ba[*]}]
set_output_delay -clock ram -max 1.7 $ro
set_output_delay -clock ram -min -1.2 $ro
set_input_delay -clock ram -max 6.2 [get_ports ram_d[*]]
set_input_delay -clock ram -min 2.8 [get_ports ram_d[*]]
# the data asked for with one edge of ram_clk is taken over with the clock edge after the next
set_multicycle_path -from [get_clocks ram] -to [get_clocks "${P}\[1\]"] -setup 2
# slow signals
set_false_path -from [get_ports {usart_* freeze_btn reset_btn mmc_cd mmc_wp ir_data ps2iec[*] iec_present phi2_n dotclk_n ioef romlh ba_in rw_in reset_in irq_in nmi_in low_d[*] low_a[*] spi_miso}]
set_false_path -to [get_ports {usart_rx sigma_* red[*] grn[*] blu[*] hsync_n vsync_n low_d[*] low_a[*] ser_out_* ps2iec_sel iec_*_out spi_clk spi_mosi flash_cs rtc_cs mmc_cs clock_io* dma_out game_out exrom_out irq_out nmi_out rw_out sa_dir sa_oe sa15_out sd_dir sd_oe}]
# the reset comes at any time and has its own synchronisers
set_false_path -from [get_registers {reset reset_cnt[*]}] -to [get_registers {*chip:core|r1[*] *chip:core|r2[*] *chip:core|r3[*]}]
