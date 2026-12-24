// 6.20.2: a hierarchical name is not allowed in the value of a parameter, even one naming a parameter.
module leaf;
  parameter int Q = 4;
endmodule
module top;
  leaf u();
  localparam int L = u.Q;
endmodule
