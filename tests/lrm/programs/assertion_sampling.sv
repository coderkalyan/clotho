// 24.3.1: a concurrent assertion in a program samples in the Preponed region, as
// it would in a module.
module top;
  bit clk, a;
  p u();
  initial begin
    #5 a = 1;
    clk = 1;
    #5 clk = 0;
    #5 clk = 1;
  end
endmodule

program p;
  assert property (@(posedge top.clk) top.a)
    $display("%0d: pass", $time);
  else
    $display("%0d: fail", $time);
  initial #20;
endprogram
