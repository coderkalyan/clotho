// 16.12: legal form of disable_iff_local_variable; the condition is a module variable.
// rst is 1 from 12 to 22, during the attempts from 5 and from 15; the one from 25 fails.
module t;
  bit clk, rst, low;
  bit hi = 1;
  property p; bit v; @(posedge clk) disable iff (rst) (hi, v = low) |=> v; endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #15 $finish;
  end
endmodule
