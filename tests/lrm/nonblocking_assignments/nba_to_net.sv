// 10.4: the left-hand side of a nonblocking assignment shall be a variable too.
module top;
  wire w;

  initial begin
    w <= 1'b1;
  end
endmodule
