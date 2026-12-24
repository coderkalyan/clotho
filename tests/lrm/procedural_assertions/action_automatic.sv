// 16.14.6.1: an automatic variable used only in the action block has the value saved per instance.
module t;
  bit clk;
  bit ok = 1;
  bit [3:0] hit;
  always @(posedge clk)
    for (int i = 0; i < 3; i++)
      assert property (ok) hit[i] = 1; else $display("fail");
  initial begin
    #10 clk = 1;
    #10 $display("%b", hit);
    $finish;
  end
endmodule
