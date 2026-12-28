// A variable of the caller has its declared width and sign in an inline block: n + 1 wraps
// at 4 bits, and the comparison with lim is signed (11.4.4, 11.6.1, 18.7).
module t;
  class C;
    rand bit [3:0] x;
    rand shortint y;
  endclass

  C c;
  bit [3:0] n = 15;
  shortint lim = -3;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == n + 4'd1; y < lim; y > -5; };
    $display("returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
