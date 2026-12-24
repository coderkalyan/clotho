// 16.14.6 (c): a clocking block identifier is inferred, and reading a signal of the block in the
// body does not prevent it.
module t;
  bit clk, dclk, d, q;
  bit ok = 1;
  clocking cb @(posedge clk);
    input d;
  endclocking
  default clocking @(posedge dclk); endclocking
  always @(cb) begin
    q = cb.d;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
