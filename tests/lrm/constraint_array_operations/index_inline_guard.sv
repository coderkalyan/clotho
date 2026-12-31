// In obj.randomize() with, an argument can be a state guard (18.7, 18.5.12). While it is 0 the
// constraint is eliminated and y takes all its values. While it is 1, y is limited to the array
// (ruling), although 0 read outside it would differ from 5.
module t;
  class C;
    rand bit [2:0] y;
  endclass

  function automatic int pick(C obj, bit on, bit [3:0] list[4]);
    int ok;
    ok = obj.randomize() with { on -> list[y] != 5; };
    return ok;
  endfunction

  C c;
  bit [3:0] values[4] = '{5, 1, 5, 1};
  bit failed;
  bit [7:0] seen[2];

  initial begin
    c = new;
    for (int r = 0; r < 2; r++)
      repeat (500) begin
        if (pick(c, r == 1, values) != 1) failed = 1;
        seen[r][c.y] = 1;
      end
    $display("failed: %0d", failed);
    for (int r = 0; r < 2; r++) begin
      $write("on %0d:", r);
      for (int k = 0; k < 8; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
