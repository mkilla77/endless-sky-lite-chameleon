-- ES-lite on the Turbo Chameleon 64 V2: connects chip/rtl/chip.sv to the board's pins (entity: chameleon2_e.vhd).
-- Board blocks (docking station, C64 keyboard and joysticks, PS/2 and LED shift registers): Peter Wendrich, LGPL.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

architecture eslite of chameleon2_toplevel is
	constant cpu_mhz : integer := 100;
	component clocks is
		port (clk50m : in std_logic; clk, mclk, pclk, rclk, locked : out std_logic; pstep, pup : in std_logic; pdone : out std_logic);
	end component;
	component chip is
		generic (CLKS : integer := cpu_mhz);
		port (
			clk, mclk, pclk, arst : in std_logic;
			locked, pdone : in std_logic; pstep, pup : out std_logic;
			hs, vs, de, underrun : out std_logic; rgb : out std_logic_vector(14 downto 0);
			sa : out std_logic_vector(12 downto 0); sba : out std_logic_vector(1 downto 0); scs_n, sras_n, scas_n, swe_n : out std_logic;
			sdqm : out std_logic_vector(1 downto 0); sdo : out std_logic_vector(15 downto 0); soe : out std_logic_vector(15 downto 0); sdi : in std_logic_vector(15 downto 0);
			sl, sr : out std_logic;
			led : out std_logic_vector(2 downto 0); joy : in std_logic_vector(27 downto 0); keys : in std_logic_vector(63 downto 0); btn : in std_logic_vector(7 downto 0);
			ps2i : in std_logic_vector(3 downto 0); ps2o : out std_logic_vector(3 downto 0);
			spi_clk, spi_mosi : out std_logic; spi_miso : in std_logic; spi_cs, spi_rtc : out std_logic;
			usb_ck, usb_rx, usb_cts_n : in std_logic; usb_tx : out std_logic;
			sim_v, sim_wr : out std_logic; sim_a : out std_logic_vector(19 downto 0); sim_d : out std_logic_vector(31 downto 0); sim_rv : in std_logic; sim_q : in std_logic_vector(31 downto 0)
		);
	end component;
	signal clk, mclk, pclk, rclk, locked, ena_1mhz, reset, arst, hs, vs, ir1, ir2, pstep, pup, pdone, spi_cs, spi_rtc : std_logic;
	signal rgb : std_logic_vector(14 downto 0);
	signal sa : std_logic_vector(12 downto 0);
	signal sba, sdqm : std_logic_vector(1 downto 0);
	signal sdo, soe, sdi : std_logic_vector(15 downto 0);
	signal led : std_logic_vector(2 downto 0);
	signal joy : std_logic_vector(27 downto 0);
	signal ps2i, ps2o : std_logic_vector(3 downto 0);
	signal btn, btn1, btn2 : std_logic_vector(7 downto 0);
	signal keys : unsigned(63 downto 0);
	signal joy1, joy2, joy3, joy4 : unsigned(6 downto 0);
	signal restore_n, dock, dock_irq, no_clock : std_logic;
	signal reset_cnt : unsigned(17 downto 0) := (others => '0');
begin
	-- not used
	iec_clk_out <= '0'; iec_atn_out <= '0'; iec_dat_out <= '0'; iec_srq_out <= '0'; nmi_out <= '0'; clock_ior <= '1'; clock_iow <= '1';
	irq_out <= not dock_irq;

	pll : clocks port map (clk50m => clk50m, clk => clk, mclk => mclk, pclk => pclk, rclk => rclk, locked => locked, pstep => pstep, pup => pup, pdone => pdone);
	ram_clk <= rclk;

	-- reset: the right button, held for 2.6 ms
	process(clk) begin
		if rising_edge(clk) then
			btn1 <= "000" & mmc_cd & dock & restore_n & freeze_btn & usart_cts; btn2 <= btn1;
			ir1 <= ir_data; ir2 <= ir1;
			if reset_btn = '0' then reset_cnt <= (others => '0'); elsif reset_cnt(17) = '0' then reset_cnt <= reset_cnt + 1; end if;
			reset <= not reset_cnt(17);
		end if;
	end process;
	btn <= btn2; arst <= reset or not locked;

	my1Mhz : entity work.chameleon_1mhz generic map (clk_ticks_per_usec => cpu_mhz) port map (clk => clk, ena_1mhz => ena_1mhz, ena_1mhz_2 => open);

	ps2iec_i : entity work.chameleon2_io_ps2iec port map (clk => pclk, ps2iec_sel => ps2iec_sel, ps2iec => ps2iec,
		ps2_mouse_clk => ps2i(2), ps2_mouse_dat => ps2i(3), ps2_keyboard_clk => ps2i(0), ps2_keyboard_dat => ps2i(1), iec_clk => open, iec_srq => open, iec_atn => open, iec_dat => open);
	shiftreg_i : entity work.chameleon2_io_shiftreg port map (clk => pclk, ser_out_clk => ser_out_clk, ser_out_dat => ser_out_dat, ser_out_rclk => ser_out_rclk, reset_c64 => reset, reset_iec => reset,
		ps2_mouse_clk => ps2o(2), ps2_mouse_dat => ps2o(3), ps2_keyboard_clk => ps2o(0), ps2_keyboard_dat => ps2o(1), led_green => led(0), led_red => led(1));

	io_i : entity work.chameleon2_io
		generic map (enable_docking_station => true, enable_cdtv_remote => false, enable_c64_joykeyb => true, enable_c64_4player => true)
		port map (clk => clk, ena_1mhz => ena_1mhz, phi2_n => phi2_n, dotclock_n => dotclk_n, reset => reset, ir_data => ir2, clock_ior => open, clock_iow => open, ioef => ioef, romlh => romlh,
			dma_out => dma_out, game_out => game_out, exrom_out => exrom_out, ba_in => ba_in, rw_out => rw_out, sa_dir => sa_dir, sa_oe => sa_oe, sa15_out => sa15_out, low_a => low_a, sd_dir => sd_dir, sd_oe => sd_oe, low_d => low_d,
			no_clock => no_clock, docking_station => dock, docking_version => open, docking_irq => dock_irq, phi_cnt => open, phi_end_1 => open,
			joystick1 => joy1, joystick2 => joy2, joystick3 => joy3, joystick4 => joy4, keys => keys, restore_key_n => restore_n, amiga_power_led => led(0), amiga_drive_led => led(2), amiga_reset_n => open, amiga_trigger => open, amiga_scancode => open);
	joy <= std_logic_vector(joy4 & joy3 & joy2 & joy1);

	core : chip port map (clk => clk, mclk => mclk, pclk => pclk, arst => arst, locked => locked, pdone => pdone, pstep => pstep, pup => pup, hs => hs, vs => vs, de => open, underrun => open, rgb => rgb,
		sa => sa, sba => sba, scs_n => open, sras_n => ram_ras, scas_n => ram_cas, swe_n => ram_we, sdqm => sdqm, sdo => sdo, soe => soe, sdi => sdi, sl => sigma_l, sr => sigma_r,
		led => led, joy => joy, keys => std_logic_vector(keys), btn => btn, ps2i => ps2i, ps2o => ps2o, spi_clk => spi_clk, spi_mosi => spi_mosi, spi_miso => spi_miso, spi_cs => spi_cs, spi_rtc => spi_rtc,
		usb_ck => usart_clk, usb_rx => usart_tx, usb_cts_n => usart_rts, usb_tx => usart_rx, sim_v => open, sim_wr => open, sim_a => open, sim_d => open, sim_rv => '0', sim_q => (others => '0'));

	-- The flash chip holds the C64 core (slot 0). It shares the SPI lines, so its select line is fixed to "off" here: no program can reach it.
	-- The clock chip is selected when high. spi.sv lets programs read it, never write to it.
	mmc_cs <= not spi_cs; flash_cs <= '1'; rtc_cs <= spi_rtc;
	ram_a <= unsigned(sa); ram_ba <= unsigned(sba); ram_ldqm <= sdqm(0); ram_udqm <= sdqm(1);
	data : for i in 0 to 15 generate ram_d(i) <= sdo(i) when soe(i) = '1' else 'Z'; end generate;
	sdi <= std_logic_vector(ram_d);

	process(pclk) begin
		if rising_edge(pclk) then
			red <= unsigned(rgb(14 downto 10)); grn <= unsigned(rgb(9 downto 5)); blu <= unsigned(rgb(4 downto 0)); hsync_n <= not hs; vsync_n <= not vs;
		end if;
	end process;
end architecture;
