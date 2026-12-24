// 7.2.2: a default member value is a constant expression.
module t;
  int v = 3;
  struct { int a = v + 1; int b; } s;
endmodule
