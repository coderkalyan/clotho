// 11.4.3, 11.6.2: the quotient of the most negative value and -1 does not fit
// and keeps only the bits of the expression's size; the remainder is zero.
module test;
  int i = 32'h8000_0000, im1 = -1;
  longint l = 64'h8000_0000_0000_0000, lm1 = -1;
  initial begin
    $display("int / = %h", i / im1);
    $display("int %% = %h", i % im1);
    $display("longint / = %h", l / lm1);
    $display("longint %% = %h", l % lm1);
  end
endmodule
