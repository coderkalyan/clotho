// 16.14.6 (c) 1: an event variable alone is inferred as the clock without an edge identifier.
module t;
  event ev;
  bit dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(ev)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 -> ev;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
