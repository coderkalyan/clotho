// The expressions of a range are singular. An array is a set member only by itself.
module t;
  class C;
    rand int x;
    int v[2];
    constraint c { x inside {[v +/- 1]}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.v[0] = 5;
    ok = c.randomize();
    $display("returned %0d, in range: %0d", ok, c.x >= 4 && c.x <= 6);
  end
endmodule
