// 6.8 Table 6-7: real variables start as 0.0.
module top;
  real     r;
  realtime t;
  initial begin
    $display("real %.1f", r);
    $display("realtime %.1f", t);
  end
endmodule
