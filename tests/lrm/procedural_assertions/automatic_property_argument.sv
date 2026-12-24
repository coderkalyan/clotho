// 16.14.6.1: an automatic variable passed to a named property is saved in the same way.
module t;
  bit clk;
  property is_one(int k);
    k == 1;
  endproperty
  always @(posedge clk)
    for (int i = 0; i < 3; i++)
      assert property (is_one(i)) $display("instance with 1"); else ;
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
