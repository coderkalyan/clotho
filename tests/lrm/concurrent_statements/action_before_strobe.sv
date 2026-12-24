// 16.14.1, 4.4.2.9: an action block runs before the Postponed region of its time step.
module top;
  bit clk, a;
  int v;

  assert property (@(posedge clk) a) v = 1; else $display("fail");

  always @(posedge clk) $strobe("%0d v=%0d", $time, v);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
