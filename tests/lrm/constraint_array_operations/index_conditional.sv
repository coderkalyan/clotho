// In an index with ?:, only the arm that the random condition selects is needed (11.3.5, ruling).
// t[y] does not exist for y == 2 and y == 3, where y itself is the index, so both are allowed.
//   y == 0: a[3] is 8.   y == 1: a[0] is 5, excluded.   y == 2: a[2] is 7.   y == 3: a[3] is 8.
module t;
  class C;
    rand bit [1:0] y;
    bit [1:0] t[2] = '{3, 0};
    bit [3:0] a[4] = '{5, 6, 7, 8};
    constraint c { a[y < 2 ? t[y] : y] != 5; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
