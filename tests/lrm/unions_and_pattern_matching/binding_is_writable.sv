module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 5;
    if (v matches tagged Valid .n) begin
      n = n + 1;
      $display("n %0d v %0d", n, v.Valid);
    end
  end
endmodule
