// 16.14.6.1: a const cast used only in the fail action has the value saved per instance.
module t;
  bit clk;
  bit ok = 1;
  bit [3:0] hit;
  int i;
  always @(posedge clk)
    for (i = 0; i < 3; i++)
      assert property (!ok) $display("pass"); else hit[const'(i)] = 1;
  initial begin
    #10 clk = 1;
    #10 $display("%b", hit);
    $finish;
  end
endmodule
