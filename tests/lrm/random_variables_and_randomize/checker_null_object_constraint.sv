// 18.11.1, 18.5.8: for randomize(null) the object in a rand handle is not an
// active random object, so its constraints are not selected and the violated
// one does not count.
class Child;
  rand int v;
  constraint k { v == 9; }
endclass

class Parent;
  rand Child c = new;
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    p.c.v = 3;
    ok = p.randomize(null);
    $display("ok=%0d v=%0d", ok, p.c.v);
  end
endmodule
