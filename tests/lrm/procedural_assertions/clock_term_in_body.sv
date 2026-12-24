// 16.14.6 (c) 2: any one term of the edge expression in the body prevents the inference.
module t;
  bit clk, dclk, x;
  bit gate = 1;
  bit ok = 1;
  default clocking @(posedge dclk); endclocking
  always @(posedge (clk & gate)) begin
    x = gate;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
