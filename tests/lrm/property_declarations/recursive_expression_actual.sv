// 16.12.17, Restriction 4: n - 1 is not a formal, contains one, and is not bound to a local one.
module top;
  bit clk;
  logic a;
  property p(int n); (n > 0) |-> (a and (1'b1 |=> p(n - 1))); endproperty a1: assert property (@(posedge clk) p(3));
endmodule
