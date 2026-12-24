// 8.17, 8.7: a subclass property is initialized after the superclass constructor
// returns: the initializer sees what that constructor did, and replaces what it
// stored in the property. A property without a default is set to its uninitialized
// value at the same point.
module t;
  class Base;
    int b = 1;
    function new();
      b = 7;
      set();
    endfunction
    virtual function void set();
    endfunction
  endclass

  class Derived extends Base;
    int copy = b;
    int x = 1;
    int y;
    virtual function void set();
      x = 5;
      y = 5;
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    $display("copy %0d", d.copy);
    $display("with default %0d", d.x);
    $display("without default %0d", d.y);
  end
endmodule
