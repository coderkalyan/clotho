// 16.12, 16.13.3: triggered in a disable condition may be of a sequence on another clock.
// s ends only at the negedge at 20, during the attempt from 15 to 25.
module t;
  bit clk, r, low;
  bit hi = 1;
  sequence s;
    @(negedge clk) r;
  endsequence
  a1: assert property (@(posedge clk) disable iff (s.triggered) hi |=> low)
    else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 r = 1;
    #10 r = 0;
    #15 $finish;
  end
endmodule
