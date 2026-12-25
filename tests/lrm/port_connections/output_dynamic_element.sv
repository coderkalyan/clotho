// An output port is a continuous assignment, which cannot write an element of a
// dynamic array.
module child(output int o);
  initial o = 1;
endmodule

module top;
  int d[];
  child c(d[0]);
endmodule
