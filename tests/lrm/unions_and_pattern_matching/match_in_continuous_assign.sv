module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Invalid;
  int y;

  assign y = v matches tagged Valid .n ? n : -1;

  initial begin
    #1 $display("%0d", y);
    v = tagged Valid 5;
    #1 $display("%0d", y);
    v = tagged Valid 6;
    #1 $display("%0d", y);
  end
endmodule
