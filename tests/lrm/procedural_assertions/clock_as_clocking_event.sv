// 16.14.6 (c) 2: the clock may appear in the body as a clocking event and still be inferred.
module t;
  bit clk, dclk, d, rose;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    rose = $rose(d, @(posedge clk));
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
