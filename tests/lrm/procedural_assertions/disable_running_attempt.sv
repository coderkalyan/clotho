// 16.14.6.4: no disable affects an attempt that is under way between two clock ticks.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : b
    a1: assert property (@(posedge clk) ok ##1 ok) $display("pass at %0d", $time); else $display("fail");
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #5 clk = 0;
    disable b.a1;
    disable b;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
