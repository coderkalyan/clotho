// 23.11, 22.8: the `default_nettype in force at the bind decides whether it can declare an
// implicit net, not the one in force at the target.
module tgt;
endmodule

module mon(input wire d);
endmodule

module top;
  tgt a();
endmodule

`default_nettype none
bind tgt mon m1(nosuch);
