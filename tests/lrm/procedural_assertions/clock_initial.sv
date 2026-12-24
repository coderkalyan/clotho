// 16.14.6: a clock is inferred for an initial procedure as for an always procedure.
module t;
  bit clk, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  initial @(posedge clk)
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
