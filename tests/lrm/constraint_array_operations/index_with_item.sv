// The iterator of a with clause can be an index, which is random when the elements are (7.12.3,
// 18.5.7.2). t[3] does not exist, so an element 3 is excluded (ruling); read as 0 it would allow
// 2 and 3, with the sum 4 + 0.
module t;
  class C;
    rand bit [1:0] a[2];
    bit [3:0] t[3] = '{1, 2, 4};
    constraint c { (a.sum() with (t[item])) inside {3, 4}; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.a[0], c.a[1]}] = 1;
    end
    $display("failed: %0d", failed);
    $write("elements:");
    foreach (seen[k]) if (seen[k]) $write(" %0d%0d", k / 4, k % 4);
    $write("\n");
  end
endmodule
