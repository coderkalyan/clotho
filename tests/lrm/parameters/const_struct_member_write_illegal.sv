// 6.20, 6.20.6: a member of a const structure is part of the constant and cannot be written.
module top;
  typedef struct {int a; int b;} s_t;
  const s_t c = '{1, 2};
  initial c.a = 2;
endmodule
