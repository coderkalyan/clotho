module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Invalid;
  int r;
  initial begin
    r = (v matches tagged Invalid) ? 1 : 2;
  end
endmodule
