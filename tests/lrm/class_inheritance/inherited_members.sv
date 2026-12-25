// 8.13: members of every ancestor are members of the subclass.
module t;
  class A;
    int x = 1;
    function void set(int v);
      x = v;
    endfunction
  endclass

  class B extends A;
    int y = 2;
  endclass

  class C extends B;
    function int sum();
      return x + y;
    endfunction
  endclass

  initial begin
    C c;
    c = new;
    $display("initial: sum %0d", c.sum());
    c.set(10);
    $display("after set: x %0d sum %0d", c.x, c.sum());
    c.y = 5;
    $display("after write: sum %0d", c.sum());
  end
endmodule
