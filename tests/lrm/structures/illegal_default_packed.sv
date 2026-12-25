// 7.2.2: a member of a packed structure cannot have a default member value.
module t;
  struct packed { bit [3:0] a = 4'h5; bit [3:0] b; } s;
endmodule
