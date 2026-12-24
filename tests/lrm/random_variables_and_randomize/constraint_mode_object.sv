// 18.9: without a constraint name, constraint_mode() acts on all constraints of
// the object, whatever the type of the handle. It does not act on those of a
// contained object, nor on the inline constraints of later calls.
class Child;
  rand bit [7:0] v;
  constraint kv { v < 10; }
endclass

class Base;
  rand bit [7:0] x;
  constraint lo { x >= 10; }
endclass

class Derived extends Base;
  rand Child c = new;
  constraint hi { x <= 20; }
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  task show(string tag);
    $display("%s lo=%0d hi=%0d", tag, d.lo.constraint_mode(),
             d.hi.constraint_mode());
  endtask

  initial begin
    b = d;
    b.constraint_mode(0);
    show("off");
    ok = d.randomize() with { x == 5; };
    $display("5 ok=%0d x=%0d", ok, d.x);
    ok = d.randomize() with { x == 25; };
    $display("25 ok=%0d x=%0d", ok, d.x);
    ok = d.randomize() with { c.v == 50; };
    $display("contained object: kv=%0d 50 ok=%0d", d.c.kv.constraint_mode(), ok);
    b.constraint_mode(1);
    show("on");
    ok = d.randomize() with { x == 5; };
    $display("5 ok=%0d", ok);
    ok = d.randomize() with { x == 25; };
    $display("25 ok=%0d", ok);
  end
endmodule
