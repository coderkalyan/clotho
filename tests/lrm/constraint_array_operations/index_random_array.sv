// The index and the elements are solved together (18.3): element i is 3 and no other is.
// The index is limited to the array (ruling).
module t;
  class C;
    rand bit [1:0] i;
    rand bit [1:0] a[3];
    constraint first { a[0] != 3; }
    constraint selected { a[i] == 3; }
    constraint others { foreach (a[j]) (j != i) -> a[j] != 3; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[4];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      for (int j = 0; j < 3; j++) if ((c.a[j] == 3) != (j == c.i)) wrong = 1;
      seen[c.i] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    $write("i:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
