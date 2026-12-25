module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 3;
    priority if (v matches tagged Invalid) $display("Invalid");
    else if (v matches tagged Valid .n &&& n > 5) $display("above five %0d", n);
    #1 $display("end");
  end
endmodule
