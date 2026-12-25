// 18.8: a random variable that is a handle has a mode of its own. rand_mode() on
// the variable or on the object that declares it changes that mode, not the
// modes inside the object the handle refers to.
class Child;
  rand int v;
endclass

class Parent;
  rand Child c = new;
endclass

module top;
  Parent p = new;

  task show(string tag);
    $display("%s: c=%0d c.v=%0d", tag, p.c.rand_mode(), p.c.v.rand_mode());
  endtask

  initial begin
    show("initial");
    p.c.rand_mode(0);
    show("handle off");
    p.c.rand_mode(1);
    show("handle on");
    p.rand_mode(0);
    show("container off");
    p.rand_mode(1);
    show("container on");
  end
endmodule
