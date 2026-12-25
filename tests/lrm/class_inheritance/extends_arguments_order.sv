// 8.7, 8.17: the implicit constructor of a class with arguments in its extends
// specifier initializes the properties after the superclass constructor returns, so an
// initializer sees what that constructor stored.
module t;
  class A;
    int a;
    function new(int x);
      a = x * 10;
    endfunction
  endclass

  class Fixed extends A(7);
    int seen = a + 1;
  endclass

  class Passed extends A(default);
    int seen = a + 2;
  endclass

  initial begin
    Fixed f;
    Passed p;
    f = new;
    $display("arguments: seen %0d", f.seen);
    p = new(3);
    $display("default: seen %0d", p.seen);
  end
endmodule
