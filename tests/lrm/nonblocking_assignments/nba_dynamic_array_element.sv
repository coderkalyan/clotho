// 10.4.2: a nonblocking assignment to an element of a dynamic array is illegal.
module top;
  int d [];

  initial begin
    d = new[2];
    d[0] <= 1;
  end
endmodule
