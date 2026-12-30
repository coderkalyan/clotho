// 18.8, 18.5.8: with an array of handles inactive, its objects are not reached
// through it. The mode of the variables inside the objects does not change, so
// randomizing one of the objects directly still draws them.
module top;
  class Leaf;
    rand int v;
  endclass

  class C;
    rand Leaf h[];
    rand int x;
  endclass

  C p = new;
  Leaf a = new;
  Leaf b = new;
  int a_was, b_was, x_was, ok;

  task keep();
    a_was = a.v;
    b_was = b.v;
    x_was = p.x;
  endtask

  task show(string name);
    $display("%s: ok=%0d a=%0d b=%0d x=%0d", name, ok, a.v != a_was,
             b.v != b_was, p.x != x_was);
  endtask

  initial begin
    p.h = '{a, b};
    p.h.rand_mode(0);
    keep();
    ok = p.randomize();
    show("h off");
    keep();
    ok = a.randomize();
    show("a itself");
    p.h.rand_mode(1);
    keep();
    ok = p.randomize();
    show("h on");
  end
endmodule
