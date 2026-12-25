// Only edges that satisfy iff when they occur are counted.
module t;
  bit clk = 0, en = 1;
  int q = 1;
  initial q <= repeat (2) @(posedge clk iff en) 2;
  always @(q) $display("t=%0d q=%0d", $time, q);
  initial begin
    #3 en = 0;
    #4 en = 1;
  end
  // Rising edges at 2, 6, 10 and 14.
  initial repeat (8) #2 clk = ~clk;
endmodule
