module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  int n = 99;
  int r;

  initial begin
    v = tagged Valid 5;
    r = v matches tagged Valid .n &&& n < 6 ? n + 1 : n + 2;
    $display("true %0d", r);
    v = tagged Valid 7;
    r = v matches tagged Valid .n &&& n < 6 ? n + 1 : n + 2;
    $display("false %0d", r);
  end
endmodule
