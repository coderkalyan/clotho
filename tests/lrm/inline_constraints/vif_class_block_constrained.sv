// A block on an object of a class declared in an interface, reached through a virtual interface
// (whose class has a constraint) (18.7, 25.9).
interface ifc;
  class C;
    rand bit [7:0] x;
    constraint k { x < 100; }
  endclass
  C c = new;
endinterface

module t;
  ifc i();
  virtual ifc v = i;
  initial begin
    #1 $display("%0d", v.c.randomize() with { x == 5; });
    $display("%0d", v.c.x);
  end
endmodule
