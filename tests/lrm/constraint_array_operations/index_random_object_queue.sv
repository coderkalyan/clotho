// The random queues of random objects are solved together with the index that selects one of them
// (18.5.8, 18.3). Elements are at most 3, so a sum of 7 needs a queue with 3 or more elements.
module t;
  class Item;
    rand bit [1:0] q[$];
  endclass

  class C;
    rand bit [1:0] y;
    rand Item h[4];
    constraint c { h[y].q.sum() with (int'(item)) == 7; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[4];
  int sum;

  initial begin
    c = new;
    foreach (c.h[j]) c.h[j] = new;
    c.h[0].q = '{0};
    c.h[1].q = '{0, 0, 0};
    c.h[2].q = '{0, 0};
    c.h[3].q = '{0, 0, 0, 0};
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      sum = 0;
      for (int j = 0; j < c.h[c.y].q.size(); j++) sum += c.h[c.y].q[j];
      if (sum != 7) wrong = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong sum: %0d", wrong);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
