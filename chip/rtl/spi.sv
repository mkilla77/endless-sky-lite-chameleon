// SPI for the SD card and the clock chip (mode 0) with a copy unit: it reads whole blocks of 512 bytes from the card into the SDRAM while the CPU does something else.
// Registers (byte offsets in io.sv):
//   40 W   send 4 bytes (highest first), R the answer      44 W send 1 byte (answer in bits 0-7 of 40)
//   48 W   bits 0-7: divider, clock = CLK / 2 / (n + 1), n at least 1; bit 8: card selected; bit 9: take the card's bits one CPU clock earlier
//          (only to find out how much time is left). Writing also stops the copy unit. R bit 0: busy (sending, or copying)
//          bit 10: the clock chip selected (PCF2123, 5 MHz at most), never together with the card. The clock can only be read: the first bit after its
//          selection, which means reading or writing, always goes out as 1 = reading, and the chip stays with it until it is selected again
//   54 W   start copying: bits 2-24 address in the SDRAM, bits 25-31 number of blocks (1-127). The card must have got its read command (17 or 18) and
//          answered it. The unit waits for the start byte FE, stores 512 bytes, checks the CRC-16, and so on. It waits for the card for ever: the program
//          looks at the time and stops it with a write to 48.
//          R bits 0-6 blocks still to come, bit 7 copying, bit 8 the card sent an error byte instead of a block (bits 0-7 of 40), bit 9 wrong CRC
// The CPU's data cache does not see the new data: throw it away (0x0000500F) when the unit has ended.
// It never sends anything but FF, so it cannot write to a card. CC0.
module spi (
	input  logic clk, rst, w40, w44, w48, w54, input logic [31:0] d, output logic [31:0] sh, output logic busy, output logic [9:0] stat,
	output logic spi_clk, spi_mosi, input logic spi_miso, output logic spi_cs, spi_rtc,
	output logic m_v, output logic [22:0] m_a, output logic [31:0] m_d, input logic m_ack); // m_v stays until m_ack
	typedef enum logic [1:0] {OFF, START, DATA, CHECK} st_t; st_t st;
	logic [7:0] div, cnt; logic [5:0] left; logic ph, early, first, fin, full, badb, badc, b; logic [1:0] in; logic [6:0] blocks, w; logic [15:0] crc;
	assign busy = left != 0 || fin || st != OFF || m_v; assign stat = {badc, badb, st != OFF || m_v, blocks}; assign b = early ? in[1] : in[0];
	always_ff @(posedge clk) begin
		in <= {in[0], spi_miso}; spi_mosi <= sh[31] | first; fin <= 1'b0; // in[0] and spi_mosi lie in the pins' own registers (syn/chip.py)
		if(left != 0) begin
			if(cnt != 0) cnt <= cnt - 1'b1;
			else begin cnt <= div; ph <= !ph; spi_clk <= !ph; if(ph) begin first <= 1'b0; sh <= {sh[30:0], b}; crc <= {crc[14:0], 1'b0} ^ (crc[15] ^ b ? 16'h1021 : 16'h0); left <= left - 1'b1; fin <= left == 6'd1; end end
		end
		if(m_ack) begin m_v <= 1'b0; m_a <= m_a + 1'b1; end
		if(w40) begin sh <= d; left <= 6'd32; cnt <= div; ph <= 1'b0; end
		if(w44) begin sh <= {d[7:0], 24'hFFFFFF}; left <= 6'd8; cnt <= div; ph <= 1'b0; end
		case(st)
			START: if(fin) begin
				sh <= '1; cnt <= div; ph <= 1'b0; crc <= '0; w <= '1;
				if(sh[7:0] == 8'hFF) left <= 6'd8; else if(sh[7:0] == 8'hFE) begin left <= 6'd32; st <= DATA; end else begin badb <= 1'b1; st <= OFF; sh <= sh; end
			end
			DATA: begin                                      // the next word starts when this one is handed over: a busy memory stops the card's clock
				if(fin) full <= 1'b1;
				if(full && !m_v) begin full <= 1'b0; m_v <= 1'b1; m_d <= {sh[7:0], sh[15:8], sh[23:16], sh[31:24]}; sh <= '1; cnt <= div; ph <= 1'b0; w <= w - 1'b1; if(w == 0) begin left <= 6'd16; st <= CHECK; end else left <= 6'd32; end
			end
			CHECK: if(fin) begin
				blocks <= blocks - 1'b1; sh <= '1; cnt <= div; ph <= 1'b0;
				if(crc != 0) begin badc <= 1'b1; blocks <= blocks; st <= OFF; end else if(blocks == 7'd1) st <= OFF; else begin left <= 6'd8; st <= START; end
			end
			default: ;
		endcase
		if(w54) begin m_a <= d[24:2]; blocks <= d[31:25]; badb <= 1'b0; badc <= 1'b0; sh <= '1; left <= 6'd8; cnt <= div; ph <= 1'b0; full <= 1'b0; st <= START; end
		if(w48) begin div <= d[7:0]; spi_cs <= d[8]; spi_rtc <= d[10] && !d[8]; first <= d[10] && !d[8]; early <= d[9]; st <= OFF; left <= '0; full <= 1'b0; ph <= 1'b0; spi_clk <= 1'b0; end
		if(rst) begin div <= 8'd124; spi_cs <= 1'b0; spi_rtc <= 1'b0; first <= 1'b0; early <= 1'b0; st <= OFF; left <= '0; full <= 1'b0; ph <= 1'b0; spi_clk <= 1'b0; sh <= '1; m_v <= 1'b0; blocks <= '0; badb <= 1'b0; badc <= 1'b0; end
	end
endmodule
