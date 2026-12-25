// 11.5.3, 9.2.2.2: a loop variable is not constant, so the longest static
// prefix of y[k] is y and overlaps y[3:0], whatever values k takes.
module t;
  logic [3:0] a = 4'h6;
  logic [7:0] y;
  always_comb y[3:0] = a; always_comb for (int k = 4; k < 8; k++) y[k] = a[k-4];
  initial #1 $display("%h", y);
endmodule
