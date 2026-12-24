// 6.19.5, 5.13: the methods' names are not reserved, so members may have them.
module top;
  enum {first, last, next, prev, num, name} v;
  initial begin
    v = next;
    $display("%s %0d %0d", v.name(), v.next(), v.num());
  end
endmodule
