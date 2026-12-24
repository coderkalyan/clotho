// 6.5, 11.5.3: the longest static prefix of m[i] is m, all of it, whatever i holds.
module top;
  logic a;
  int i = 1;
  logic m [2]; assign m[0] = a; initial m[i] = 1'b0;
endmodule
