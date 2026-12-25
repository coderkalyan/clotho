module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Invalid;
  initial begin
    if (v matches tagged Invalid .n) $display("match");
  end
endmodule
