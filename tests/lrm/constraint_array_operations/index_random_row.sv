// A random index selects a row of a random array for inside and for a reduction (11.4.13, 7.12.3).
// The index, the elements, x and n are solved together (18.3). y is limited to the rows of m
// (ruling), although a row of zeros would allow x == 0 and n == 0.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] m[2][2];
    rand bit [1:0] x;
    rand bit [3:0] n;
    constraint membership { x inside {m[y]}; }
    constraint reduction { n == m[y].sum() with (4'(item)); }
  endclass

  C c;
  bit failed, outside_selected, outside_other, wrong_sum;
  bit seen[4];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y < 2) begin
        if (c.x != c.m[c.y][0] && c.x != c.m[c.y][1]) outside_selected = 1;
        if (c.x != c.m[1 - c.y][0] && c.x != c.m[1 - c.y][1]) outside_other = 1;
        if (c.n != c.m[c.y][0] + c.m[c.y][1]) wrong_sum = 1;
      end
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("x outside the selected row: %0d", outside_selected);
    $display("x outside the other row: %0d", outside_other);
    $display("wrong sum: %0d", wrong_sum);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
