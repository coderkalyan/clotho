// 16.5, 4.5: a clock tick made by an action block is evaluated in a second pass through
// the Observed region of the same time step.
module top;
  bit clk, clk2, a, b;

  assert property (@(posedge clk) a) clk2 = 1; else $display("a fails");

  assert property (@(posedge clk2) b)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    a = 1; b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
