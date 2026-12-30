// super.randomize() in a method of a derived class randomizes the whole object, with the
// derived class's variables and constraints (8.15, 18.5.8, 18.6.1, 18.6.3).
module t;
  class A;
    rand int x;
    constraint c { x inside {[0:9]}; }
  endclass

  class B extends A;
    rand int y;
    constraint d { x > 8; y == x; }
    function int f();
      return super.randomize();
    endfunction
    function int g();
      return super.randomize() with { x == 9; };
    endfunction
  endclass

  B b;
  int ret;

  initial begin
    b = new;
    ret = b.f();
    $display("%0d %0d %0d", ret, b.x, b.y);
    b.x = 0;
    b.y = 0;
    ret = b.g();
    $display("%0d %0d %0d", ret, b.x, b.y);
  end
endmodule
