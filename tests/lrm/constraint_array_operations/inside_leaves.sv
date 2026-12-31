// A multidimensional array in the set of inside stands for its singular elements, and a slice
// for the elements it selects (11.4.13, 7.4.5).
module t;
  class C;
    rand bit [3:0] x, y;
    bit [3:0] m[2][2] = '{'{1, 3}, '{5, 7}};
    bit [3:0] a[4] = '{2, 4, 6, 8};
    constraint whole { x inside {m}; }
    constraint slice { y inside {a[1:2], 9}; }
  endclass

  C c;
  bit failed;
  bit seen_x[16], seen_y[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("two dimensions:");
    foreach (seen_x[i]) if (seen_x[i]) $write(" %0d", i);
    $write("\nslice:");
    foreach (seen_y[i]) if (seen_y[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
