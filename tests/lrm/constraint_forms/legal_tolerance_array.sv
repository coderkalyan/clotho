// An array element is singular, so it can be the center of a tolerance range (11.4.13).
module t;
  class C;
    rand int x;
    int v[2];
    constraint c { x inside {[v[0] +/- 1]}; }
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
