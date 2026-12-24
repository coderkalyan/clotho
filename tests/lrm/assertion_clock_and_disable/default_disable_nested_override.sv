// 16.15: a nested module's own default disable iff overrides the one from outside.
// r1 is 1 at the tick at 15, r2 at the one at 25.
module t;
  bit clk, r1, r2, low;
  default disable iff r1;
  module inner;
    default disable iff r2;
    a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  endmodule
  always #5 clk = !clk;
  initial begin
    #12 r1 = 1;
    #10 r1 = 0; r2 = 1;
    #10 $finish;
  end
endmodule
