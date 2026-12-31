// Whole arrays in an inline constraint block, with operands of the caller (18.7.1): a
// reduction, `inside` and `unique` over arrays of the object and of the caller.
module t;
  class C;
    rand bit [3:0] d[4];
    rand bit [3:0] x;
    int w[3] = '{2, 4, 6};
    constraint c { foreach (d[k]) d[k] < 8; }
  endclass

  C c;
  int n;
  bit [3:0] v;
  bit [3:0] list[3] = '{1, 4, 9};
  bit [3:0] q[$] = '{3, 5};
  bit failed, bad_sum, bad_state, bad_unique;
  bit seen_inside[16];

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
    end
    $display("failed: %0d", failed);
    $display("sum differs: %0d", bad_sum);
    $display("sum differs from the object's: %0d", bad_state);
    $write("inside:");
    foreach (seen_inside[k]) if (seen_inside[k]) $write(" %0d", k);
    $write("\n");
    $display("unique broken: %0d", bad_unique);
  end
endmodule
