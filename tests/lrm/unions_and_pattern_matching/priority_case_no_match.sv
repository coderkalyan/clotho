module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 3;
    priority case (v) matches
      tagged Invalid            : $display("Invalid");
      tagged Valid .n &&& n > 5 : $display("above five %0d", n);
    endcase
    #1 $display("end");
  end
endmodule
