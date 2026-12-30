// Whole arrays in an inline constraint block, with operands of the caller (18.7.1): a
// reduction, `inside`, `unique` and a random index, over arrays of the object and of the
// caller.
module t;
  class C;
    rand bit [3:0] d[4];
    rand bit [3:0] x;
    rand bit [2:0] i;
    int w[3] = '{2, 4, 6};
    constraint c { foreach (d[k]) d[k] < 8; }
  endclass

  C c;
  int n;
  bit [3:0] v;
  bit [3:0] list[3] = '{1, 4, 9};
  bit [3:0] q[$] = '{3, 5};
  bit failed, bad_sum, bad_state, bad_unique, bad_index, bad_list_index;
  bit seen_inside[16], seen_index[4], seen_list_index[3];

  initial begin
    c = new;
    repeat (300) begin
      n = $urandom_range(0, 20);
      if (c.randomize() with { d.sum() with (int'(item)) == local::n; } != 1) failed = 1;
      if (c.d.sum() with (int'(item)) != n) bad_sum = 1;

      // w is a state array of the object: its sum is 12.
      if (c.randomize() with { d.sum() with (int'(item)) == w.sum(); } != 1) failed = 1;
      if (c.d.sum() with (int'(item)) != 12) bad_state = 1;

      if (c.randomize() with { x inside {local::list, local::q}; } != 1) failed = 1;
      seen_inside[c.x] = 1;

      v = 4'($urandom_range(0, 7));
      if (c.randomize() with { unique {d, local::v}; } != 1) failed = 1;
      foreach (c.d[k]) begin
        if (c.d[k] == v) bad_unique = 1;
        foreach (c.d[j]) if (j != k && c.d[j] == c.d[k]) bad_unique = 1;
      end

      // A position past the array is no solution.
      if (c.randomize() with { d[i] == local::v; } != 1) failed = 1;
      if (c.i > 3) bad_index = 1;
      else begin
        if (c.d[c.i] != v) bad_index = 1;
        seen_index[c.i] = 1;
      end

      if (c.randomize() with { x == local::list[i]; } != 1) failed = 1;
      if (c.i > 2) bad_list_index = 1;
      else begin
        if (c.x != list[c.i]) bad_list_index = 1;
        seen_list_index[c.i] = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("sum differs: %0d", bad_sum);
    $display("sum differs from the object's: %0d", bad_state);
    $write("inside:");
    foreach (seen_inside[k]) if (seen_inside[k]) $write(" %0d", k);
    $write("\n");
    $display("unique broken: %0d", bad_unique);
    $display("element differs: %0d, caller's element differs: %0d", bad_index, bad_list_index);
    $write("indexes:");
    foreach (seen_index[k]) if (seen_index[k]) $write(" %0d", k);
    $write("\ncaller's indexes:");
    foreach (seen_list_index[k]) if (seen_list_index[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
