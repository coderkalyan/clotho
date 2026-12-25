// 7.2.1: a packed structure cannot have an unpacked array as a member.
module t;
  struct packed { bit [3:0] a; bit [3:0] b [2]; } s;
endmodule
