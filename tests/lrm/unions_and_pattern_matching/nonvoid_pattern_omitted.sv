module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Valid 5;
  initial begin
    if (v matches tagged Valid) $display("match");
  end
endmodule
