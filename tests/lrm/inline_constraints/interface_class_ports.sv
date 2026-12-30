// A block on an object of a class declared in an interface, reached through an interface port
// and a modport port (18.7, 25.5).
interface ifc;
  class C;
    rand bit [7:0] x;
  endclass
  C c = new;
  modport mp(ref c);
endinterface

module p(ifc a, ifc.mp b);
  initial begin
    #1 $display("%0d", a.c.randomize() with { x == 5; });
    $display("%0d", a.c.x);
    $display("%0d", b.c.randomize() with { x == 6; });
    $display("%0d", a.c.x);
  end
endmodule

module t;
  ifc i();
  p p1(i, i);
endmodule
