// 6.6.8: a continuous assignment to an interconnect net.
module leaf(inout wire p);
endmodule

module top;
  interconnect n;
  leaf l (n);
  assign n = 1'b1;
endmodule
