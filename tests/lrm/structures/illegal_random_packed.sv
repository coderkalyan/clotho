// 7.2 (footnote 20): a member of a packed structure cannot have a random
// qualifier.
module t;
  struct packed { rand bit [3:0] a; bit [3:0] b; } s;
endmodule
