// A `let` expands to its expression (LRM 11.12), so an `inside` in its body or in a default argument is an
// `inside` of the constraint, with the comparisons of its members (LRM 11.4.13). The same `let` in ordinary code
// is bound at that use.
module t;
  let in12(v) = v inside {1, 2};
  let inw(v, w = (v inside {[4:5]})) = w;

  class C;
    rand bit [3:0] x, y;
    constraint k { in12(x); inw(y); }
  endclass

  C c;
  bit sx[16], sy[16];
  int bad;

  initial begin
    c = new;
    repeat (200) if (c.randomize() == 1) begin sx[c.x] = 1; sy[c.y] = 1; end else bad++;
    $write("x:");
    foreach (sx[i]) if (sx[i]) $write(" %0d", i);
    $write(" y:");
    foreach (sy[i]) if (sy[i]) $write(" %0d", i);
    $write("\n");
    $display("bad %0d; ordinary use %0d %0d %0d", bad, in12(4'd2), in12(4'd3), inw(4'd9));
  end
endmodule
