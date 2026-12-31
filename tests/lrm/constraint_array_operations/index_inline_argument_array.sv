// In obj.randomize() with, the array is an argument of the calling function and the index is the
// random member y (18.7). The local variable y is hidden by the member: with its value 1 the
// element would be 1 and the call would fail.
module t;
  class C;
    rand bit [1:0] y;
  endclass

  function automatic int pick(C obj, bit [3:0] list[4]);
    bit [1:0] y = 1;
    int ok;
    ok = obj.randomize() with { list[y] == 5; };
    return ok;
  endfunction

  C c;
  bit [3:0] values[4] = '{5, 1, 5, 1};
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (pick(c, values) != 1) failed = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
