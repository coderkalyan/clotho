// 6.5: a member of a structure variable cannot have two continuous assignments.
module t;
  struct { byte a; byte b; } s;
  assign s.a = 8'h01, s.a = 8'h02;
endmodule
