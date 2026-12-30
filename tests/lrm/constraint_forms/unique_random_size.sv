// A member of a unique group gives the size of a random array in the same call, and the
// groups made in a foreach over that array follow its new size (18.4, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] n, m;
    rand bit [1:0] d[];
    constraint u { unique {n, m}; }
    constraint size { d.size() == n; }
    constraint neighbors { foreach (d[i]) if (i > 0) unique {d[i - 1], d[i]}; }
  endclass

  C c;
  bit seen[4];
  bit failed, equal_members, wrong_size, equal_neighbors;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.n == c.m) equal_members = 1;
      if (c.d.size() != c.n) wrong_size = 1;
      for (int i = 1; i < c.d.size(); i++) if (c.d[i - 1] == c.d[i]) equal_neighbors = 1;
      seen[c.n] = 1;
    end
    $display("failed: %0d", failed);
    $display("n equal to m: %0d", equal_members);
    $display("size differs from n: %0d", wrong_size);
    $display("equal neighbors: %0d", equal_neighbors);
    $write("sizes:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
