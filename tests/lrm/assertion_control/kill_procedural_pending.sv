// 20.11, 16.14.6: Kill flushes pending procedural assertion instances.
module top;
  bit clk, stop;
  bit v = 1;
  int n;

  always @(posedge clk) begin
    a1: assert property (@(posedge clk) v) $display("tick %0d: pass", n);
    if (stop) $assertcontrol(5);
  end

  task tick;
    n++;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    stop = 1;
    tick;
    stop = 0;
    $assertcontrol(3);
    tick;
  end
endmodule
