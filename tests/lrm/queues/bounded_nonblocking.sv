// 7.10.5, 10.4.2: the update of a nonblocking assignment writes the bounded queue too
// and discards the elements beyond its bound, with a warning.
module top;
  int q[$] = {1, 2, 3, 4, 5};
  int b[$:2];

  initial begin
    b <= q;
    #1 $display("%0d: %0d %0d %0d", b.size(), b[0], b[1], b[2]);
  end
endmodule
