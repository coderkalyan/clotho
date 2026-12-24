// 16.12.17, Restriction 1: no strong operator on a property that depends on a recursive one.
module top;
  bit clk;
  logic a, go;
  property r; a and (1'b1 |=> r); endproperty property d; go |=> r; endproperty a1: assert property (@(posedge clk) s_nexttime d);
endmodule
