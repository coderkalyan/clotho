// A body without random variables is still a constraint that must hold in every
// iteration, including one in the middle.
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 2, 4};
    constraint c { foreach (q[i]) q[i] < 5; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("all true: ok=%0d", ok);
    c.q[1] = 7;
    ok = c.randomize();
    $display("middle false: ok=%0d", ok);
  end
endmodule
