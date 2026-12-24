// 4.4.2.6: all code of an action block runs in the Reactive region, also after it was suspended,
// so it resumes after the NBA updates of that time step.
module top;
  bit clk, a, gate;
  int q;

  always @(posedge clk) q <= q + 1;

  cover property (@(posedge clk) a) @(posedge clk) $display("%0d event q=%0d", $time, q);
  cover property (@(posedge clk) a) #20 $display("%0d delay q=%0d", $time, q);
  cover property (@(posedge clk) a) wait (gate) $display("%0d wait q=%0d", $time, q);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0; a = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1; gate = 1;
    #5 clk = 0;
  end
endmodule
