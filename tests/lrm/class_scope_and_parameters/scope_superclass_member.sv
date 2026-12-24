// 8.23: within a derived class, :: reaches the hidden non-static and protected
// members of any superclass, in the current object.
class A;
  int v = 1;
  protected int p = 10;
  function int f();
    return 100;
  endfunction
endclass

class B extends A;
  int v = 2;
  function int f();
    return 200;
  endfunction
endclass

class D extends B;
  int v = 3;
  function int f();
    return 300;
  endfunction
  function void set();
    A::v = 5;
  endfunction
  function void show(string who);
    $display("%s properties %0d %0d %0d", who, A::v, B::v, v);
    $display("%s methods %0d %0d %0d", who, A::f(), B::f(), f());
    $display("%s protected %0d", who, A::p);
  endfunction
endclass

module t;
  D x = new;
  D y = new;
  initial begin
    x.set();
    x.show("x");
    y.show("y");
  end
endmodule
