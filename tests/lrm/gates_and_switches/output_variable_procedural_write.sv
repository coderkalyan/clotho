// 10.3.2: a variable that a gate drives has no procedural assignment.
module top;
  logic v, a;
  buf g1 (v, a); initial v = 1'b0;
endmodule
