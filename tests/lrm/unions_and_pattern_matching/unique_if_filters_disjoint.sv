module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  task show;
    unique if (v matches tagged Valid .p &&& p > 10) $display("big %0d", p);
    else if (v matches tagged Invalid) $display("Invalid");
    else if (v matches tagged Valid .q &&& q <= 10) $display("little %0d", q);
  endtask

  initial begin
    v = tagged Valid 15;
    show;
    v = tagged Invalid;
    show;
    v = tagged Valid 5;
    show;
    unique0 if (v matches tagged Invalid) $display("unique0: Invalid");
    else if (v matches tagged Valid 1) $display("unique0: one");
    #1 $display("end");
  end
endmodule
