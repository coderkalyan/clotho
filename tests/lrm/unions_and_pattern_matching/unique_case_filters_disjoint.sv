module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  task show;
    unique case (v) matches
      tagged Invalid              : $display("Invalid");
      tagged Valid .n &&& n < 0   : $display("negative %0d", n);
      tagged Valid .n &&& n >= 0  : $display("not negative %0d", n);
    endcase
  endtask

  initial begin
    v = tagged Invalid;
    show;
    v = tagged Valid (-4);
    show;
    v = tagged Valid 4;
    show;
    #1 $display("end");
  end
endmodule
