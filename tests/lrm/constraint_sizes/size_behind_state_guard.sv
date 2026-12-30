// A false guard of state eliminates the size constraint. The array then keeps the
// size it has. That is decided for each call.
module top;
  class C;
    bit on;
    rand bit [7:0] d[];
    constraint sizes { on -> d.size() == 4; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.d = new[2];
    ok = c.randomize();
    $display("off: ok=%0d size=%0d", ok, c.d.size());
    c.on = 1;
    ok = c.randomize();
    $display("on: ok=%0d size=%0d", ok, c.d.size());
    c.d = new[3];
    c.on = 0;
    ok = c.randomize();
    $display("off: ok=%0d size=%0d", ok, c.d.size());
  end
endmodule
