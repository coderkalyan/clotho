// 16.12.17, Restriction 1: iff negates each of its operands, also the right one (F.3.4.3.2).
module top;
  bit clk;
  logic a, b;
  property r; a and (1'b1 |=> r); endproperty a1: assert property (@(posedge clk) b iff r);
endmodule
