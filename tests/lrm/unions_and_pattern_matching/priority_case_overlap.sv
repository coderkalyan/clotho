module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 3;
    priority case (v) matches
      tagged Valid 3  : $display("three");
      tagged Valid .n : $display("value %0d", n);
      tagged Invalid  : $display("Invalid");
    endcase
    #1 $display("end");
  end
endmodule
