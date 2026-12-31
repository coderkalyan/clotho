// In obj.randomize() with, a foreach over a member array can use elements of another member array
// as indexes into an argument array (18.7, 18.5.7.1). Index 3 is outside it and is excluded
// (ruling); read as 0 it would allow a[i] == 0.
module t;
  class C;
    rand bit [2:0] a[3];
    rand bit [1:0] y[3];
  endclass

  function automatic int pick(C obj, bit [2:0] list[3]);
    int ok;
    ok = obj.randomize() with { foreach (a[i]) a[i] == list[y[i]]; };
    return ok;
  endfunction

  C c;
  bit [2:0] values[3] = '{4, 5, 6};
  bit failed, wrong;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (pick(c, values) != 1) failed = 1;
      for (int i = 0; i < 3; i++) begin
        if (c.a[i] != c.y[i] + 4) wrong = 1;
        seen[c.y[i]] = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
