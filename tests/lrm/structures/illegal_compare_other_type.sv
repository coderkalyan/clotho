// 11.2.2: structures that are compared must have equivalent types; the same
// members are not enough.
module t;
  typedef struct { int a; int b; } st1;
  typedef struct { int a; int b; } st2;
  st1 x;
  st2 y;
  initial $display("%b", x == y);
endmodule
