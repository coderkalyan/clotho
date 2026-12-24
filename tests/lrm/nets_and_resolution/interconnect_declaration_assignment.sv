// 6.7.1: an interconnect net with an assignment in its declaration.
module leaf(inout wire p);
endmodule

module top;
  interconnect n = 1'b1; leaf l (n);
endmodule
