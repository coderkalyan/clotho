// 11.3.6: the iff condition is part of the event expression, so it cannot contain an assignment.
module top;
  bit a, b, clk;
  always @(a) $display("a");
  always @(posedge clk iff (b = a)) $display("clk");
  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 clk = 1;
  end
endmodule
