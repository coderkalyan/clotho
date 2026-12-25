module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  int n = 99;

  task show;
    if (v matches tagged Valid .n &&& n == 5) $display("bound %0d", n);
    else $display("outer %0d", n);
  endtask

  initial begin
    v = tagged Valid 5;
    show;
    v = tagged Valid 6;
    show;
    $display("after %0d", n);
  end
endmodule
