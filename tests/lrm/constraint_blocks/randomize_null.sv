// randomize(null) checks every iteration with the current values.
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 2, 3};
    constraint c { foreach (q[i]) x > q[i]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.x = 4;
    ok = c.randomize(null);
    $display("all true: ok=%0d x=%0d", ok, c.x);
    c.q[1] = 4;
    ok = c.randomize(null);
    $display("middle false: ok=%0d x=%0d", ok, c.x);
  end
endmodule
