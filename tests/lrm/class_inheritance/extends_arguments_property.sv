// 8.17, 8.7: the implicit constructor of a class with arguments in its extends
// specifier passes them on and also initializes the properties of the class.
module t;
  class A;
    int a;
    function new(int x);
      a = x * 10;
    endfunction
  endclass

  class Fixed extends A(7);
    int c = 5;
  endclass

  class Passed extends A(default);
    int c = 6;
  endclass

  initial begin
    Fixed f;
    Passed p;
    f = new;
    $display("arguments: base %0d own %0d", f.a, f.c);
    p = new(3);
    $display("default: base %0d own %0d", p.a, p.c);
  end
endmodule
