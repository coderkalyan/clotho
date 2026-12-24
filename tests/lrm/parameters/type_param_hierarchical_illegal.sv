// 6.20.3: a hierarchical name is not allowed as the value of a type parameter.
module leaf;
  parameter type T = byte;
endmodule
module top;
  leaf u();
  localparam type L = u.T;
endmodule
