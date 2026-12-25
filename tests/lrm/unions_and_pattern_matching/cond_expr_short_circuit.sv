module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  int r;

  function automatic bit probe(int id);
    $display("clause %0d", id);
    return 1'b1;
  endfunction

  function automatic int operand(int x);
    $display("operand %0d", x);
    return x;
  endfunction

  initial begin
    v = tagged Invalid;
    r = v matches tagged Valid .n &&& probe(1) ? n : -1;
    $display("Invalid %0d", r);
    v = tagged Valid 5;
    r = v matches tagged Valid .n &&& probe(2) ? n : -1;
    $display("Valid %0d", r);
    r = v matches tagged Valid .n ? operand(n) : operand(99);
    $display("Valid %0d", r);
    v = tagged Invalid;
    r = v matches tagged Valid .n ? operand(n) : operand(99);
    $display("Invalid %0d", r);
  end
endmodule
