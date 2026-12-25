module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  localparam int P = 4;
  vint_t v = tagged Valid 7;

  initial begin
    case (v) matches
      tagged Valid P  : $display("equal to P");
      tagged Valid .P : $display("bound %0d", P);
      tagged Invalid  : $display("Invalid");
    endcase
    $display("P %0d", P);
  end
endmodule
