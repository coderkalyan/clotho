// 16.14.7: $inferred_disable is determined where the property is instantiated, not declared.
// r1 is 1 at the tick at 15, r2 at the one at 25.
module t;
  bit clk, r1, r2, low;
  default disable iff r1;
  property p(r = $inferred_disable);
    @(posedge clk) disable iff (r) low;
  endproperty
  if (1) begin : g
    default disable iff r2;
    a1: assert property (p) else $display("fail at %0d", $time);
  end
  always #5 clk = !clk;
  initial begin
    #12 r1 = 1;
    #10 r1 = 0; r2 = 1;
    #10 $finish;
  end
endmodule
