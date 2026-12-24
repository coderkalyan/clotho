// 16.14.6 (c) 1, 6.17: a variable that is not of type event needs an edge identifier to be inferred,
// also when it stands alone.
module t;
  bit clk, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(clk)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
