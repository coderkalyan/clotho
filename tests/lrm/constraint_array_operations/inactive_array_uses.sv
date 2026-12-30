// An inactive array is state: inside draws from the values it holds and a random index selects
// among them, and the call leaves them unchanged (18.8, 11.4.13, 18.5.7.1).
module t;
  class C;
    rand bit [3:0] x;
    rand bit [1:0] i;
    rand bit [3:0] a[4];
    constraint member { x inside {a}; }
    constraint index { a[i] == 6; }
  endclass

  C c;
  bit failed, changed;
  bit seen_x[16], seen_i[4];

  initial begin
    c = new;
    c.a = '{3, 6, 8, 6};
    c.a.rand_mode(0);
    repeat (400) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != 3 || c.a[1] != 6 || c.a[2] != 8 || c.a[3] != 6) changed = 1;
      seen_x[c.x] = 1;
      seen_i[c.i] = 1;
    end
    $write("failed: %0d, changed: %0d, x:", failed, changed);
    foreach (seen_x[k]) if (seen_x[k]) $write(" %0d", k);
    $write(", i:");
    foreach (seen_i[k]) if (seen_i[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
