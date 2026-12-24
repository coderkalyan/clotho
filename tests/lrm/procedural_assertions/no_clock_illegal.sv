// 16.14.6: no clock is inferred without an edge identifier, and there is no default clocking.
module t;
  bit clk;
  bit on = 1;
  bit ok = 1;
  always @(clk iff on)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 $finish;
  end
endmodule
