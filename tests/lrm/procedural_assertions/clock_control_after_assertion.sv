// 16.14.6: the clock is inferred for the whole procedure, so also for an assertion that precedes
// its event control.
module t;
  bit clk, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  initial begin
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
    @(posedge clk);
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
