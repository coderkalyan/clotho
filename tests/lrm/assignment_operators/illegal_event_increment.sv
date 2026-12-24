// 11.3.6, 11.4.2: ++ is an assignment operator, so an event expression cannot contain it.
module top;
  bit a, b, clk;
  always @(a++) $display("a");
  always @(posedge clk iff b) $display("clk");
  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 clk = 1;
  end
endmodule
