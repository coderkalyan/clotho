module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t a = tagged Valid 11;

  initial begin
    automatic vint_t b = tagged Valid 12;
    $display("a %0d b %0d", a.Valid, b.Valid);
  end
endmodule
