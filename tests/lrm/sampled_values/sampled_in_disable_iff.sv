// A disable condition uses current values, but $sampled in it gives the sampled one.
module top;
  bit clk, rst, ok;

  assert property (@(posedge clk) disable iff ($sampled(rst)) ok)
    else $display("checked at %0d", $time);

  initial begin
    #10 rst = 1;  // sampled as 0 at 10
    clk = 1;
    #5 clk = 0;
    #5 rst = 0;   // sampled as 1 at 20
    clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
  end
endmodule
