// In a method, randomize(...) with without a prefix is the call for its own object. Its
// arguments are properties, also if the method has an argument of that name, and null makes
// it a check (18.7, 18.11, 18.11.1).
module t;
  class C;
    rand bit [15:0] x, y;

    function int choose(int y);
      return randomize(y) with { y == x + 1; };
    endfunction

    function int check(int v);
      return randomize(null) with { x == v; };
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 10;
    ret = c.choose(500);
    $display("(y): %0d, %0d %0d", ret, c.x, c.y);
    ret = c.check(10);
    $display("(null), holds: %0d, %0d %0d", ret, c.x, c.y);
    ret = c.check(12);
    $display("(null), violated: %0d, %0d %0d", ret, c.x, c.y);
  end
endmodule
