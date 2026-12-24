module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  initial begin
    $display("%0d", tagged Valid 5);
  end
endmodule
