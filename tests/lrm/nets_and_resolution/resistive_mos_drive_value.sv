// 28.14, Table 28-8: strong 0 through two rnmos in series and strong 1 through two rpmos in
// series are both reduced to weak, so they conflict.
module top;
  wire lo = 1'b0;
  wire st = 1'b1;
  wire a, b, w;
  rnmos s1 (a, lo, 1'b1);
  rnmos s2 (w, a, 1'b1);
  rpmos s3 (b, st, 1'b0);
  rpmos s4 (w, b, 1'b0);
  initial #1 $display("%b", w);
endmodule
