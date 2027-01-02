// A procedural assign to an input port variable is illegal (6.5), also through a ref port
// connected to it, which is that variable (23.3.3.2).
module assigner(ref int r);
  initial assign r = 1;
endmodule

module child(input int i);
  assigner a(i);
endmodule

module top;
  int v;
  child c(v);
endmodule
