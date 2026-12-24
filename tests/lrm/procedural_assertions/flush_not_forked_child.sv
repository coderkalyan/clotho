// 16.14.6: a forked child is a process with its own queue, which a flush of the parent leaves.
module t;
  bit clk;
  bit ok = 1;
  int x;
  always @(x)
    fork
      assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
    join_none
  initial begin
    #10 x = 1;
    #0 x = 2;
    #0 clk = 1;
    #10 $finish;
  end
endmodule
