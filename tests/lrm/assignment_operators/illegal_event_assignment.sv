// 11.3.6: an event expression cannot contain an assignment, even in parentheses.
module top;
  bit a, b, clk;
  always @((a = b)) $display("a");
  always @(posedge clk iff b) $display("clk");
  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 clk = 1;
  end
endmodule
