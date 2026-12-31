// An array in the set of inside has the elements of the size chosen in the call. With size 0 it
// matches nothing (11.4.13, 18.4).
module t;
  class C;
    rand bit hit;
    rand bit [1:0] x;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[0:3]}; }
    constraint c { hit == (x inside {d}); }
  endclass

  C c;
  bit failed, wrong, found;
  bit [1:0] seen[4];

  initial begin
    c = new;
    c.d = new[6];
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      found = 0;
      foreach (c.d[i]) if (c.d[i] == c.x) found = 1;
      if (c.hit != found) wrong = 1;
      if (c.d.size() < 4) seen[c.d.size()][c.hit] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    foreach (seen[i]) $display("size %0d: miss %0d, hit %0d", i, seen[i][0], seen[i][1]);
  end
endmodule
