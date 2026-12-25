// 23.5: an extern declaration gives the ports of a module without defining it. The
// definition can follow, and .* connects the declared ports.
extern module sub(input logic [7:0] a, output logic [7:0] y);

module top;
  logic [7:0] a = 8'h11;
  wire [7:0] y;
  sub u(.*);
  initial #1 $display("y=%h", y);
endmodule

module sub(input logic [7:0] a, output logic [7:0] y);
  assign y = a + 8'h01;
endmodule
