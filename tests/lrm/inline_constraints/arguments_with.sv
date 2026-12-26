// The arguments of randomize() are the only random variables of the inline block too. They
// are members of the object, whether declared rand or not, also if the caller has a variable
// of that name (18.7, 18.11).
module t;
  class C;
    rand bit [15:0] x, y;
    int v;
  endclass

  C c;
  int y = 7;
  int ret;

  initial begin
    c = new;
    c.x = 100;
    ret = c.randomize(y) with { y == x + 1; };
    $display("(y): %0d, %0d %0d %0d, caller %0d", ret, c.x, c.y, c.v, y);
    ret = c.randomize(v) with { v == x + y; };
    $display("(v): %0d, %0d %0d %0d, caller %0d", ret, c.x, c.y, c.v, y);
  end
endmodule
