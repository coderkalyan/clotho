// The delayed update happens in the NBA region, after active and inactive events.
module t;
  int q = 1;
  initial q <= #5 2;
  initial begin
    #5 $display("active q=%0d", q);
    #0 $display("inactive q=%0d", q);
  end
  always @(q) $display("update t=%0d q=%0d", $time, q);
endmodule
