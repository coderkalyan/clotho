// 6.6.8: an interconnect net in a procedural expression.
module leaf(inout wire p);
endmodule

module top;
  interconnect n;
  leaf l (n);
  initial $display("%b", n);
endmodule
