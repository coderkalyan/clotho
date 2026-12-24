// 16.14.6 (a): the delay inside a blocking assignment is a blocking timing control too.
module t;
  bit clk, dclk, q;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
    q = #1 1;
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
