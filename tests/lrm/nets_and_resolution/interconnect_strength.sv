// 6.7.1: an interconnect net with a charge strength.
module leaf(inout wire p);
endmodule

module top;
  interconnect (small) n; leaf l (n);
endmodule
