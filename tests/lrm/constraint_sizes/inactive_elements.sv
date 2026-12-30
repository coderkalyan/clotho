// The elements of an array that is switched off, or missing from the argument
// list, are state: they keep 1 and 2, and x avoids those values. After that the
// array is random again.
module top;
  class C;
    rand bit [1:0] d[];
    rand bit [1:0] x;
    constraint c { foreach (d[i]) x != d[i]; }
  endclass

  C c;
  bit [3:0] seen_x, seen_d[2];
  int fails, changes;

  initial begin
    c = new;
    c.d = '{1, 2};

    c.d.rand_mode(0);
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() != 2 || c.d[0] != 1 || c.d[1] != 2) changes++;
      seen_x[c.x] = 1;
    end
    $display("rand_mode(0): fails=%0d changes=%0d x=%b", fails, changes, seen_x);

    c.d.rand_mode(1);
    fails = 0;
    changes = 0;
    seen_x = 0;
    repeat (200) begin
      if (c.randomize(x) != 1) fails++;
      if (c.d.size() != 2 || c.d[0] != 1 || c.d[1] != 2) changes++;
      seen_x[c.x] = 1;
    end
    $display("randomize(x): fails=%0d changes=%0d x=%b", fails, changes, seen_x);

    fails = 0;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      foreach (seen_d[i]) seen_d[i][c.d[i]] = 1;
    end
    $display("randomize(): fails=%0d size=%0d d[0]=%b d[1]=%b", fails, c.d.size(),
             seen_d[0], seen_d[1]);
  end
endmodule
