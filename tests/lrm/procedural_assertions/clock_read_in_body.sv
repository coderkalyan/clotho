// 16.14.6 (c) 2: a clock that the body reads is not inferred.
module t;
  bit clk, dclk, x;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    x = clk;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
