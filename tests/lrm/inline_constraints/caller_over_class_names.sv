// local:: and an identifier list reach the caller's variable where the object's class has a
// constraint block, type or method of the name (18.7, 18.7.1).
module t;
  class C;
    rand int n;
    typedef byte b;
    constraint a { n < 100; }
    function int f();
      return 7;
    endfunction
  endclass
  C c;
  int a = 4, b = 5, f = 6;
  int ret;
  initial begin
    c = new;
    ret = c.randomize() with { n == local::a; };
    $display("%0d, %0d", ret, c.n);
    ret = c.randomize() with (n) { n == b; };
    $display("%0d, %0d", ret, c.n);
    ret = c.randomize() with { n == local::f; };
    $display("%0d, %0d", ret, c.n);
  end
endmodule
