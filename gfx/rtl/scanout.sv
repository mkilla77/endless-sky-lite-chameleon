// 800x600 at 60 Hz (40 MHz), 16 bits per pixel from SDRAM. One block RAM (512 pixels) between memory and screen.
// Asks for 64 bytes (32 pixels) at a time; "urgent" when less than URG pixels are waiting or on their way.
module scanout #(parameter URG = 192) (
	input  logic mclk, mrst, input logic [18:0] base, // frame buffer address / 64, taken over at the start of a frame
	output logic rv, output logic [22:0] ra, output logic urgent, input logic ack, input logic dv, input logic [31:0] dd,
	output logic flip,                               // one mclk: a new frame starts, "base" was taken
	input  logic pclk, prst, output logic hs, vs, de, output logic [14:0] rgb, output logic underrun);
	// ---- screen side
	logic [10:0] h; logic [9:0] v; logic odd, tog, empty; logic [31:0] q; logic act;
	assign act = h < 800 && v < 600;
	always_ff @(posedge pclk) if(prst) begin h <= '0; v <= 10'd600; odd <= 1'b0; tog <= 1'b0; de <= 1'b0; hs <= 1'b0; vs <= 1'b0; underrun <= 1'b0; rgb <= '0; end
	else begin
		if(h == 1055) begin h <= '0; v <= v == 627 ? 10'd0 : v + 1'b1; if(v == 603) tog <= !tog; end else h <= h + 1'b1; // the next frame is fetched from line 604 on
		de <= act; hs <= h >= 840 && h < 968; vs <= v >= 601 && v < 605;
		if(act) begin odd <= !odd; rgb <= odd ? q[30:16] : q[14:0]; if(empty) underrun <= 1'b1; end else rgb <= '0;
	end
	// ---- memory side
	logic [2:0] ts; logic run; logic [18:0] a; logic [13:0] left; logic [9:0] lvl; logic [8:0] used; // used: words in the FIFO or asked for
	logic sett; logic [8:0] rp, rg, rg1, rg2, wcnt;
	always_ff @(posedge pclk) if(prst) begin rp <= '0; rg <= '0; end else if(act && odd) begin rp <= rp + 1'b1; rg <= (rp + 1'b1) ^ ((rp + 1'b1) >> 1); end
	function automatic logic [8:0] bin(input logic [8:0] g); logic [8:0] b; b[8] = g[8]; for(int i = 7; i >= 0; --i) b[i] = b[i+1] ^ g[i]; return b; endfunction
	logic [8:0] rb;
	assign ra = {a, 4'b0000};
	always_ff @(posedge mclk) if(mrst) begin ts <= '0; run <= 1'b0; rv <= 1'b0; left <= '0; wcnt <= '0; rg1 <= '0; rg2 <= '0; rb <= '0; used <= '0; urgent <= 1'b0; flip <= 1'b0; a <= '0; end
	else begin
		ts <= {ts[1:0], tog}; flip <= 1'b0; rg1 <= rg; rg2 <= rg1; rb <= bin(rg2);
		used <= wcnt - rb;                             // wcnt counts words asked for
		urgent <= run && used < 9'(URG / 2);
		if(ts[2] != ts[1]) begin a <= base; left <= 14'd15000; flip <= 1'b1; run <= 1'b1; end
		else if(ack) begin a <= a + 1'b1; left <= left - 1'b1; wcnt <= wcnt + 9'd16; if(left == 1) run <= 1'b0; end
		rv <= run && !ack && left != 0 && !(rv && ack) && used <= 9'd208 && !(ts[2] != ts[1]) && !sett;
		sett <= ack; 
	end
	afifo #(.W(32), .A(8)) f (.wclk(mclk), .wrst(mrst), .push(dv), .d(dd), .full(), .wempty(), .rclk(pclk), .rrst(prst), .pop(act && odd), .q, .empty);
endmodule
