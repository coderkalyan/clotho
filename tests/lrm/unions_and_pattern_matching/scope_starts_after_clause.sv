module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Valid 7;
  int n = 5;

  initial begin
    if (n == 5 &&& v matches tagged Valid .n &&& n == 7) $display("match %0d", n);
    else $display("no match");
  end
endmodule
