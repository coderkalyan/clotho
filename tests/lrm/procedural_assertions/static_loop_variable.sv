// 16.14.6.1: a static loop variable without a const cast is sampled, so every instance sees the
// final value of the previous execution.
module t;
  bit clk;
  int i;
  always @(posedge clk)
    for (i = 0; i < 2; i++)
      assert property (i == 2) $display("2 at %0d", $time); else $display("not 2 at %0d", $time);
  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
