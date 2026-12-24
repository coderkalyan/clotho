module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 3;
    unique if (v matches tagged Invalid) $display("Invalid");
    else if (v matches tagged Valid 1) $display("one");
    #1 $display("end");
  end
endmodule
