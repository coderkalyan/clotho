// An array of the caller can be the set of inside: its elements are the members (11.4.13,
// 18.7).
module t;
  class C;
    rand bit [3:0] x;
  endclass

  C c;
  int list[3] = '{1, 4, 9};
  int ret;
  bit seen[16];
  bit ok;

  initial begin
    c = new;
    ok = 1;
    repeat (1000) begin
      ret = c.randomize() with { x inside {list}; };
      if (ret != 1) ok = 0;
      seen[c.x] = 1;
    end
    $write("returned 1: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
