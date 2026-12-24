// 16.12: the disable condition may test the end point of a clocked sequence with triggered.
// s ends at 15 only, in the attempts from 5 and from 15; those from 25 and 35 fail 2 ticks later.
module t;
  bit clk, r, low;
  bit hi = 1;
  sequence s;
    @(posedge clk) r;
  endsequence
  a1: assert property (@(posedge clk) disable iff (s.triggered) hi ##2 low)
    else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 r = 1;
    #10 r = 0;
    #35 $finish;
  end
endmodule
