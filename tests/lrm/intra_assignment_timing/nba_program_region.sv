// A delayed assignment from a program updates in the Re-NBA region, after the NBA region.
module t;
  int q = 1, n = 0;
  p p1 ();
  initial #5 n <= 1;
  always @(n) $display("after nba q=%0d", q);
endmodule
program p;
  initial begin
    t.q <= #5 2;
    #6 $display("t=6 q=%0d", t.q);
  end
endprogram
