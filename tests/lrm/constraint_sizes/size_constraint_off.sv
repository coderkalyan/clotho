// A constraint block that is off does not constrain the size, and the array keeps
// the size it has. That is decided for each call.
module top;
  class C;
    rand bit [7:0] d[];
    constraint sizes { d.size() == 4; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.d = new[2];
    c.sizes.constraint_mode(0);
    ok = c.randomize();
    $display("off: ok=%0d size=%0d", ok, c.d.size());
    c.sizes.constraint_mode(1);
    ok = c.randomize();
    $display("on: ok=%0d size=%0d", ok, c.d.size());
    c.d = new[3];
    c.sizes.constraint_mode(0);
    ok = c.randomize();
    $display("off: ok=%0d size=%0d", ok, c.d.size());
  end
endmodule
