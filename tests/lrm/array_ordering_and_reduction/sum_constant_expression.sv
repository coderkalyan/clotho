// 11.2.1, 7.12.3: a reduction of a parameter array is a constant built-in method call.
module top;
  localparam int P[3] = '{2, 3, 4};
  localparam int S = P.sum();
  logic [S-1:0] v;
  initial $display("S=%0d bits=%0d", S, $bits(v));
endmodule
