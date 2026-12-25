// 7.2.1: an unpacked structure cannot have a signing.
module t;
  struct signed { int f1; logic f2; } s;
endmodule
