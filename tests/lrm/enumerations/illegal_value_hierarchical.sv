// 6.19: a hierarchical name is not allowed in the value of a name, even of a parameter.
module sub;
  parameter int P = 3;
endmodule

module top;
  sub u();
  enum {A = u.P, B} v;
  initial $display("done");
endmodule
