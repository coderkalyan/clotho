// 28.3.6: an interconnect must be as long as the array; a scalar one is not shared by it.
module child (inout wire p);
endmodule

module top;
  interconnect n;
  child c [3:0] (n);
endmodule
