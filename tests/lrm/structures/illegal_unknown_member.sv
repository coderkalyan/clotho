// 23.7: a dotted name that starts with a variable is a select of it, so it must
// name a member of its type; it cannot be a hierarchical name instead.
module t;
  struct { int a; } s;
  initial $display("%0d", s.b);
endmodule
