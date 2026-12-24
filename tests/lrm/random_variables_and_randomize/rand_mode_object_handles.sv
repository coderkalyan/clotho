// 18.8: rand_mode() on an object does not change the modes inside the objects it
// contains. A handle that is not rand names no random variable, so rand_mode()
// after it acts on its object.
class Child;
  rand int v;
endclass

class Parent;
  rand Child c = new;
  Child plain = new;
endclass

module top;
  Parent p = new;

  task show(string tag);
    $display("%s: c.v=%0d plain.v=%0d", tag, p.c.v.rand_mode(),
             p.plain.v.rand_mode());
  endtask

  initial begin
    p.rand_mode(0);
    show("container off");
    p.plain.rand_mode(0);
    show("plain handle off");
    p.rand_mode(1);
    show("container on");
    p.plain.rand_mode(1);
    show("plain handle on");
  end
endmodule
