// A body without random variables is still a constraint that must hold.
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 4};
    constraint c { foreach (q[i]) q[i] < 5; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("all true: ok=%0d", ok);
    c.q.push_back(7);
    ok = c.randomize();
    $display("last false: ok=%0d", ok);
  end
endmodule
