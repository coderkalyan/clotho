// 16.14.6.2: resuming an always_latch on a change of a dependent signal clears its queue, even when
// the new execution queues nothing.
module t;
  bit clk;
  bit ok = 1;
  int x, q;
  always_latch
    if (x == 1) begin
      q = x;
      assert property (@(posedge clk) ok) $display("not flushed"); else $display("fail");
    end
  initial begin
    #10 x = 1;
    #0 x = 2;
    #0 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
