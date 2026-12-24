// 24.3.1: an assertion clocked by a program variable is evaluated in the same
// time slot, by iterating back through the Observed region.
module top;
  bit a;
  p u();
endmodule

program p;
  bit pclk;
  assert property (@(posedge pclk) top.a)
    $display("%0d: pass", $time);
  else
    $display("%0d: fail", $time);
  initial begin
    #5 top.a = 1;
    pclk = 1;
    #5 pclk = 0;
    #5 pclk = 1;
    #5;
  end
endprogram
