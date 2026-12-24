// 7.2.1: a packed structure cannot have a member that is not integral.
module t;
  struct packed { bit [3:0] a; real r; } s;
endmodule
