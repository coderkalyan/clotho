// 16.6, 16.14.6.1: an automatic variable in the disable condition has the value saved per instance.
module t;
  bit clk;
  bit ok = 1;
  bit [3:0] off = 4'b0010;
  bit [3:0] hit;
  always @(posedge clk)
    for (int i = 0; i < 3; i++)
      assert property (disable iff (off[i]) ok) hit[i] = 1; else $display("fail");
  initial begin
    #10 clk = 1;
    #10 $display("%b", hit);
    $finish;
  end
endmodule
