// A block on an object of a class declared in an interface, reached through a virtual interface
// (that a class holds) (18.7, 25.9).
interface ifc;
  class C;
    rand bit [7:0] x;
  endclass
  C c = new;
endinterface

class Driver;
  virtual ifc v;
  task run();
    $display("%0d", v.c.randomize() with { x == 5; });
    $display("%0d", v.c.x);
  endtask
endclass

module t;
  ifc i();
  Driver d = new;
  initial begin
    #1 d.v = i;
    d.run();
  end
endmodule
