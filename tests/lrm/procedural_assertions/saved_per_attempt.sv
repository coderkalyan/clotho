// 16.14.6.1: an attempt keeps its own saved value while a later execution saves another.
module t;
  bit clk;
  bit ok = 1;
  int n;
  always @(posedge clk) begin
    automatic int v;
    n = n + 1;
    v = n;
    assert property (ok ##1 (n == v)) $display("%0d at %0d", v, $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 $finish;
  end
endmodule
