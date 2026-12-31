// An element can be the index into its own array (11.5.2). a[0] == 0 would select a[0] itself,
// which is then 0 and not 3. a[0] == 3 makes a[3] equal to a[0].
module t;
  class C;
    rand bit [1:0] a[4];
    constraint c { a[a[0]] == 3; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[c.a[0]] != 3) wrong = 1;
      seen[c.a[0]] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong element: %0d", wrong);
    $write("a[0]:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
