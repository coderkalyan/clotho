// 18.9: constraints start active. An inactive one is not considered until it is
// made active again. The name may be any constraint of the class hierarchy.
class Base;
  rand bit [7:0] x;
  constraint lo { x >= 10; }
endclass

class Derived extends Base;
  constraint hi { x <= 20; }
endclass

module top;
  Derived p = new;
  int below, inside_both, above;

  task show(string tag);
    below = p.randomize() with { x == 5; };
    inside_both = p.randomize() with { x == 15; };
    above = p.randomize() with { x == 25; };
    $display("%s lo=%0d hi=%0d: 5 %0d, 15 %0d, 25 %0d", tag,
             p.lo.constraint_mode(), p.hi.constraint_mode(), below,
             inside_both, above);
  endtask

  initial begin
    show("initial");
    p.lo.constraint_mode(0);
    show("lo off");
    p.lo.constraint_mode(1);
    show("lo on");
  end
endmodule
