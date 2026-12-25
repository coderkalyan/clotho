module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  initial begin
    v = tagged Bogus 5;
  end
endmodule
