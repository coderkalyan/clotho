// 23.5: a module declared with the ports .* has the parameters and port declarations of
// its extern declaration.
extern module sub #(parameter int W = 4) (input logic [W-1:0] a, output logic [W-1:0] y);

module top;
  logic [3:0] a4 = 4'h1;
  logic [7:0] a8 = 8'h10;
  wire [3:0] y4;
  wire [7:0] y8;
  sub u4(a4, y4);
  sub #(8) u8(a8, y8);
  initial #1 $display("y4=%h y8=%h", y4, y8);
endmodule

module sub(.*);
  assign y = a + W;
endmodule
