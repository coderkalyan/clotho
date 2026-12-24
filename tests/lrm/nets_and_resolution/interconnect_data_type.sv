// 6.7.1: an interconnect net with a data type.
module leaf(inout wire [3:0] p);
endmodule

module top;
  interconnect logic [3:0] n; leaf l (n);
endmodule
