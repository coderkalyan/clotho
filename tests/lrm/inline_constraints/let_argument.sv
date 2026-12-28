// An argument of a let is resolved where the let is used. In the inline block of its body it
// stays the caller's variable, although the object has a member of that name (11.12, F.4,
// 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  let fill(obj, n) = obj.randomize() with { x == n; };

  C c;
  int lim = 200;
  int ret;

  initial begin
    c = new;
    ret = fill(c, lim);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
