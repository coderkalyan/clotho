// 16.14.6 (a): the delay of a nonblocking assignment does not block and leaves the inference alone.
module t;
  bit clk, dclk, q;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    q <= #1 1;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
