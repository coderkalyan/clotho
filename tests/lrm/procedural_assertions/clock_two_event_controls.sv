// 16.14.6 (b): a second event control prevents the inference, even after the assertion.
module t;
  bit clk, other, dclk;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
    @(negedge other);
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
