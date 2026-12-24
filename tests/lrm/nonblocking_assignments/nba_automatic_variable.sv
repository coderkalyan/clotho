// 10.4.2: a nonblocking assignment to an automatic variable is illegal.
module top;
  initial begin
    automatic int a;
    a <= 1;
  end
endmodule
