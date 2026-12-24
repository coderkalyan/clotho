// 16.15 a: a disable iff in the asserted named property also replaces the default condition.
// r1 is 1 at the tick at 15, r2 at the one at 25.
module t;
  bit clk, r1, r2, low;
  default disable iff r1;
  property p;
    disable iff (r2) low;
  endproperty
  a1: assert property (@(posedge clk) p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 r1 = 1;
    #10 r1 = 0; r2 = 1;
    #10 $finish;
  end
endmodule
