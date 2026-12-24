module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  int v = 5;
  initial begin
    if (v matches tagged Valid .n) $display("match");
  end
endmodule
