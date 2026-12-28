// A condition with a constraint set counts as one implication for each member. The
// first member sets the size and the second one waits for it. With on = 0 both
// are eliminated and the array keeps its size.
module top;
  class C;
    bit on;
    rand int a[];
    constraint c { on -> { a.size() == 3; a[0] == 5; } }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.a = '{1};
    ok = c.randomize();
    $display("off: ok=%0d size=%0d", ok, c.a.size());
    c.on = 1;
    ok = c.randomize();
    $display("on: ok=%0d size=%0d a[0]=%0d", ok, c.a.size(), c.a[0]);
  end
endmodule
