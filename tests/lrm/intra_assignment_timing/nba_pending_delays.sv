// A new delayed assignment does not cancel those already pending.
module t;
  int q = 0, i;
  initial
    for (i = 1; i <= 3; i++)
      q <= #(i * 10) i;
  always @(q) $display("t=%0d q=%0d", $time, q);
endmodule
