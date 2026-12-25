// 20.6.2: $bits of a string is not valid at elaboration, even of a parameter.
module top;
  localparam string S = "abc";
  localparam int N = $bits(S);
endmodule
