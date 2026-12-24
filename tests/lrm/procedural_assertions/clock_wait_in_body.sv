// 16.14.6 (a), (b): a wait statement prevents the inference, even if it would not suspend.
module t;
  bit clk, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    wait (ok);
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
