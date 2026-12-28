// 18.3, 18.6.1: a derived class inherits the random arrays of its base class
// and adds its own. randomize() is virtual, so a call through a base class
// handle draws both.
module top;
  class Base;
    rand int b[];
  endclass

  class Derived extends Base;
    rand int d[$];
  endclass

  Derived obj = new;
  Base handle;
  int ok, drawn_b, drawn_d;

  initial begin
    obj.b = new[4];
    repeat (3) obj.d.push_back(0);
    handle = obj;
    ok = handle.randomize();
    foreach (obj.b[i]) if (obj.b[i] != 0) drawn_b++;
    foreach (obj.d[i]) if (obj.d[i] != 0) drawn_d++;
    $display("ok=%0d", ok);
    $display("base: size=%0d drawn=%0d", obj.b.size(), drawn_b);
    $display("derived: size=%0d drawn=%0d", obj.d.size(), drawn_d);
  end
endmodule
