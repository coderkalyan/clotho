// 16.14.6: with an edge identifier the clock is inferred and no default clocking is needed.
module t;
  bit clk;
  bit on = 1;
  bit ok = 1;
  always @(posedge clk iff on)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 $finish;
  end
endmodule
