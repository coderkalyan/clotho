// 16.14: a concurrent assertion can be placed in a checker.
checker check_high(event clock, logic sig);
  assert property (@clock sig)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);
endchecker

module top;
  bit clk;
  logic a;

  check_high c(posedge clk, a);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0; a = 0;
    #5 clk = 1;
  end
endmodule
