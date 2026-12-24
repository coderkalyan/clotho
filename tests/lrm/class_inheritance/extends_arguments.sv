// 8.17: arguments in the extends specifier go to the superclass constructor at each
// construction, with or without a constructor in the subclass.
module t;
  int drawn = 0;

  function automatic int draw();
    drawn = drawn + 1;
    return drawn * 10;
  endfunction

  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Fixed extends Base(5);
  endclass

  class Drawn extends Base(draw());
    int w;
    function new(int w);
      this.w = w;
    endfunction
  endclass

  class Local extends Base(5); int z; function new(); z = 1; endfunction endclass

  initial begin
    Fixed f;
    Drawn a;
    Drawn b;
    Local l;
    f = new;
    $display("fixed %0d", f.v);
    a = new(1);
    b = new(2);
    $display("first %0d %0d", a.v, a.w);
    $display("second %0d %0d", b.v, b.w);
    l = new;
    $display("local %0d %0d", l.v, l.z);
  end
endmodule
