// 6.7.1: an interconnect net with more than one delay.
module leaf(inout wire p);
endmodule

module top;
  interconnect #(1, 2, 3) n; leaf l (n);
endmodule
