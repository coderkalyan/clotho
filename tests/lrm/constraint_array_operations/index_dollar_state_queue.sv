// In the index of a queue, $ is the last index (7.10), here 3. y == 0 selects the 2, and y > 3
// gives an index outside the queue, which is excluded (ruling), although 0 read there would differ
// from 2.
module t;
  class C;
    rand bit [2:0] y;
    bit [3:0] q[$] = '{5, 1, 5, 2};
    constraint c { q[$ - y] != 2; }
  endclass

  C c;
  bit failed;
  bit seen[8];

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
