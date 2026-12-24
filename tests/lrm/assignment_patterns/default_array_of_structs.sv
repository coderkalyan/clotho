// 10.9.1: default applies by the rules for structures to each unmatched structure element.
module top;
  struct { int a; byte b; } v [2];
  initial begin
    v = '{0:'{1, 2}, default:3};
    $display("%0d,%0d %0d,%0d", v[0].a, v[0].b, v[1].a, v[1].b);
  end
endmodule
