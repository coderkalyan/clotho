// 16.2, 16.3: an immediate assertion tests the current value, not one sampled at the clock edge, and its
// action runs before the next statement, on every execution, even for values that last no time.
module top;
  logic clk = 0;
  logic v = 0;
  int y = 0;
  always @(posedge clk) begin
    v = 0;
    assert (v) else y = 1;
    $display("y=%0d", y);
    v = 1;
    assert (v) y = 2;
    $display("y=%0d", y);
    for (int i = 0; i < 4; i++) begin
      v = ~v;
      assert (v) y += 10; else y += 100;
    end
    $display("y=%0d", y);
  end
  initial #5 clk = 1;
endmodule
