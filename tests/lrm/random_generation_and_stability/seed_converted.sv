// 20.14.1, 20.14.2, 13.5: the seed is an inout argument, converted to and from the type of the
// variable, so the same value seeds the same stream whatever type holds it.
module t;
  int a = -1, d = 5;
  longint b = -1;
  logic [7:0] c = 5;
  int ra, rb;
  initial begin
    ra = $random(a);
    rb = $random(b);
    $display("%b %b", ra == rb, b == a);
    ra = $dist_uniform(d, 0, 1000);
    rb = $dist_uniform(c, 0, 1000);
    $display("%b %b", ra == rb, c === d[7:0]);
  end
endmodule
