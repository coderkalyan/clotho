// 16.14.6.1: a const cast of a static variable saves the value it has when the instance is queued.
module t;
  bit clk;
  int i;
  always @(posedge clk)
    for (i = 0; i < 3; i++)
      assert property (const'(i) == 1) $display("instance with 1"); else ;
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
