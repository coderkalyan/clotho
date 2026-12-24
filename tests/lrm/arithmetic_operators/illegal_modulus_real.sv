// Table 11-1: the operands of % are integral; a real one is illegal.
module test;
  int  i, y;
  real r;
  initial begin
    i = 7;
    r = 2.0;
    y = i % r;
    $display("%0d", y);
  end
endmodule
