// A block on an object of a class declared in an interface, reached through the instance (18.7).
interface ifc;
  class C;
    rand bit [7:0] x;
  endclass
  C c = new;
endinterface

module t;
  ifc i();
  initial begin
    #1 $display("%0d", i.c.randomize() with { x == 5; });
    $display("%0d", i.c.x);
  end
endmodule
