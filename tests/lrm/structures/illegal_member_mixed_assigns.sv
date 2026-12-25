// 6.5: a member of a structure variable cannot have both a continuous and a
// procedural assignment.
module t;
  struct { byte a; byte b; } s;
  assign s.a = 8'h01; initial s.a = 8'h02;
endmodule
