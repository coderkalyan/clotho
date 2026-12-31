// In obj.randomize() with, one array of the object is indexed by its random member y and by k, an
// argument of the calling function, which is state (18.7). a[2] is 1, so y is not 2.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] a[4];
  endclass

  function automatic int pick(C obj, bit [1:0] k);
    int ok;
    ok = obj.randomize() with { a[y] == 3; a[k] == 1; };
    return ok;
  endfunction

  C c;
  bit failed, wrong_y, wrong_k;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (pick(c, 2) != 1) failed = 1;
      if (c.a[c.y] != 3) wrong_y = 1;
      if (c.a[2] != 1) wrong_k = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong element at y: %0d", wrong_y);
    $display("wrong element at k: %0d", wrong_k);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
