// In obj.randomize() with, an argument can give the size of a member array (18.7, 18.4), and the
// random index is limited to that size (ruling). Before each call the array has 6 elements.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] d[];
  endclass

  function automatic int pick(C obj, int count);
    int ok;
    ok = obj.randomize() with { d.size() == count; d[y] != 3; };
    return ok;
  endfunction

  C c;
  bit failed, wrong_size, wrong;
  bit seen[4];

  initial begin
    c = new;
    for (int n = 1; n < 4; n++) begin
      foreach (seen[j]) seen[j] = 0;
      repeat (200) begin
        c.d = new[6];
        if (pick(c, n) != 1) failed = 1;
        if (c.d.size() != n) wrong_size = 1;
        if (c.y < c.d.size()) if (c.d[c.y] == 3) wrong = 1;
        seen[c.y] = 1;
      end
      $write("size %0d:", n);
      foreach (seen[j]) if (seen[j]) $write(" %0d", j);
      $write("\n");
    end
    $display("failed: %0d", failed);
    $display("wrong size: %0d", wrong_size);
    $display("wrong element: %0d", wrong);
  end
endmodule
