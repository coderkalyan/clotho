// inside over a queue stands for the elements it holds, of a rand queue and of one that is
// state (11.4.13).
module t;
  class C;
    rand bit [3:0] x, y;
    rand bit [3:0] q[$];
    bit [3:0] s[$];
    constraint values { foreach (q[i]) q[i] == i + 2; }
    constraint member { x inside {q}; y inside {s, 9}; }
  endclass

  C c;
  bit failed;
  bit seen_x[16], seen_y[16];

  initial begin
    c = new;
    c.q = '{0, 0, 0};
    c.s = '{5, 7};
    repeat (400) begin
      if (c.randomize() != 1) failed = 1;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $write("failed: %0d, x:", failed);
    foreach (seen_x[k]) if (seen_x[k]) $write(" %0d", k);
    $write(", y:");
    foreach (seen_y[k]) if (seen_y[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
