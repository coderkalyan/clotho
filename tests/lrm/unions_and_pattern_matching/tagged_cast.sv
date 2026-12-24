module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;

  initial
    case (vint_t'(tagged Valid 3)) matches
      tagged Invalid  : $display("Invalid");
      tagged Valid .n : $display("Valid %0d", n);
    endcase
endmodule
