// 16.12.17, Restriction 1: a property that depends on a recursive one shall not be negated.
module top;
  bit clk;
  logic a, go;
  property r; a and (1'b1 |=> r); endproperty property d; go |=> r; endproperty a1: assert property (@(posedge clk) not d);
endmodule
