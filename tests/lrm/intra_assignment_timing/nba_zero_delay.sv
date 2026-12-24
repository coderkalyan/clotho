// #0 in a nonblocking assignment updates in the NBA region of the same time step.
module t;
  int q = 1;
  initial begin
    #1 q <= #0 2;
    $display("active q=%0d", q);
    #0 $display("inactive q=%0d", q);
  end
  always @(q) $display("update t=%0d q=%0d", $time, q);
endmodule
