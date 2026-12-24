// 11.3.6: the event expressions of this design assign nothing.
module top;
  bit a, b, clk;
  always @(a) $display("a");
  always @(posedge clk iff b) $display("clk");
  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 clk = 1;
  end
endmodule
