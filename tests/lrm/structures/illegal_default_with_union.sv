// 7.2.2: no member of an unpacked structure that contains a union can have a
// default member value, not only the union.
module t;
  struct { int a = 1; union { int i; shortreal f; } n; } s;
endmodule
