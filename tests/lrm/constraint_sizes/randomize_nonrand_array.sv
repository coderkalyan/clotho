// A dynamic array that is not declared rand is random for a call that lists it.
// Its size is not constrained and stays 3. In the next call it is state again.
module top;
  class C;
    bit [1:0] d[];
    rand bit [1:0] x;
    constraint c { foreach (d[i]) d[i] != i; }
  endclass

  C c;
  bit [3:0] seen_d[3], seen_x;
  bit [1:0] old_d[3];
  int fails, changes;

  initial begin
    c = new;
    c.d = '{1, 2, 3};
    c.x = 2;
    repeat (200) begin
      if (c.randomize(d) != 1) fails++;
      if (c.x != 2) changes++;
      foreach (seen_d[i]) seen_d[i][c.d[i]] = 1;
    end
    $display("randomize(d): fails=%0d size=%0d x changes=%0d", fails, c.d.size(), changes);
    foreach (seen_d[i]) $display("  d[%0d]=%b", i, seen_d[i]);

    fails = 0;
    changes = 0;
    foreach (old_d[i]) old_d[i] = c.d[i];
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      foreach (old_d[i]) if (c.d[i] != old_d[i]) changes++;
      seen_x[c.x] = 1;
    end
    $display("randomize(): fails=%0d size=%0d d changes=%0d x=%b", fails, c.d.size(),
             changes, seen_x);
  end
endmodule
