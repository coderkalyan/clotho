// 16.14.6 (c): two event expressions qualify, so none is inferred and the default clocking applies.
module t;
  bit clk, rst, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk or posedge rst)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
