// The result of inside, 0 or 1, can be the index (11.4.13). a[0] is 7, so y is outside the set.
module t;
  class C;
    rand bit [2:0] y;
    bit [3:0] a[2] = '{7, 9};
    constraint c { a[y inside {[2:4], 6}] == 7; }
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
