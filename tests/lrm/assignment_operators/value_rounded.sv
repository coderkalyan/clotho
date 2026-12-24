// 11.3.6: a real assigned to an int yields the rounded integer.
module top;
  int i;
  real r;
  initial begin
    r = (i = 2.6);
    $display("r=%4.2f i=%0d", r, i);
  end
endmodule
