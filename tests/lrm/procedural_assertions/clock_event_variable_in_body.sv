// 16.14.6 (c) 2: an event variable that the body uses elsewhere is not inferred.
module t;
  event ev;
  bit dclk, seen;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(ev) begin
    seen = ev.triggered;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 -> ev;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
