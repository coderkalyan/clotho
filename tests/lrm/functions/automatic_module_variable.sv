// 6.21: a variable of an automatic module declared outside its procedures is
// static, so a nonblocking assignment to it is legal.
module automatic top;
  int i;

  initial begin
    i <= 4;
    #1 $display("%0d", i);
  end
endmodule
