// 20.11, 16.14.6: Kill flushes only the specified assertion's pending procedural instances.
module top;
  bit clk;
  bit v = 1;

  always @(posedge clk) begin : main
    a1: assert property (@(posedge clk) v) $display("a1");
    a2: assert property (@(posedge clk) v) $display("a2");
    $assertkill(0, top.main.a1);
  end

  initial begin
    #5 clk = 1;
    #5 $display("done");
  end
endmodule
