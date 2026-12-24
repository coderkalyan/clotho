// 7.2 (footnote 20): only a tagged union can have a void member.
module t;
  struct { int a; void v; } s;
endmodule
