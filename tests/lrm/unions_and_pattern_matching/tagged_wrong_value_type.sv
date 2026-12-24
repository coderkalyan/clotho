module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  typedef struct { int a; int b; } pair_t;
  vint_t v;
  pair_t s = '{1, 2};
  initial begin
    v = tagged Valid s;
  end
endmodule
