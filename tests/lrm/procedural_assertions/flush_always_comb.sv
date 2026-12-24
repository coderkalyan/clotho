// 16.14.6.2: resuming an always_comb on a change of a dependent signal flushes its queue.
module t;
  bit clk;
  int x;
  always_comb
    if (x != 0)
      assert property (@(posedge clk) const'(x) == 2) $display("latest"); else $display("flushed");
  initial begin
    #10 x = 1;
    #0 x = 2;
    #0 clk = 1;
    #10 $finish;
  end
endmodule
