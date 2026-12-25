// 16.12.17, Restriction 1: b #-# r is not (b |-> not r), which negates r (16.12.9).
module top;
  bit clk;
  logic a, b;
  property r; a and (1'b1 |=> r); endproperty a1: assert property (@(posedge clk) b #-# r);
endmodule
