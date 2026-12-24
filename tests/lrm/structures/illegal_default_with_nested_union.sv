// 7.2.2: a structure contains a union also when the union is inside a nested
// structure, so its members cannot have default member values.
module t;
  struct { int a = 1; struct { union { int i; shortreal f; } u; } n; } s;
endmodule
