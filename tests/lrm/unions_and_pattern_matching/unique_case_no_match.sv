module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 3;
    unique case (v) matches
      tagged Invalid : $display("Invalid");
      tagged Valid 1 : $display("one");
      tagged Valid 2 : $display("two");
    endcase
    #1 $display("end");
  end
endmodule
