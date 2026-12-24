// 14.10, 16.5: a clocking block's event ticks in the time step of its clock; a is still sampled.
// a falls together with the edge at 5 and rises together with the edge at 15.
module t;
  bit clk;
  bit a = 1;
  clocking cb @(posedge clk); endclocking
  a1: assert property (@cb a) else $display("fail at %0d", $time);
  initial begin
    #5 clk = 1; a = 0;
    #5 clk = 0;
    #5 clk = 1; a = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 $finish;
  end
endmodule
