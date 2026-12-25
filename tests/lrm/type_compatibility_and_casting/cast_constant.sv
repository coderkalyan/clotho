// A cast of a constant is a constant, for parameters and for ranges.
module top;
  localparam int N = int'(2.6);
  localparam int M = byte'(8'd200);
  logic [N:0] v;
  logic [4'(20):0] w;
  initial $display("%0d %0d %0d", M, $bits(v), $bits(w));
endmodule
