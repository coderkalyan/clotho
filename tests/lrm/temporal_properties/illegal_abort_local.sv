// 16.12.14: an abort condition does not refer to a local variable.
module top;
  bit clk, start, a, d;
  property p;
    bit v;
    (start, v = d) ##1 1'b1 |-> reject_on (v) a;
  endproperty
  assert property (@(posedge clk) p);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
