// 16.12.2: the sequence of a sequence property shall not admit an empty match.
module top;
  bit clk;
  logic a;
  a1: assert property (@(posedge clk) a[*0:1]);
endmodule
