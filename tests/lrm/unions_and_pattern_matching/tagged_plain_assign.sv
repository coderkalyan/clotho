module test;
  typedef union tagged { void Invalid; int Valid; } vint_t;
  vint_t v;
  initial begin
    v = 5;
  end
endmodule
