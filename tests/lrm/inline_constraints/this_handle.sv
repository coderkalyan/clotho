// `this` alone is the handle of the randomized object, which a guard may compare (8.11,
// 18.5.12, 18.7, 18.7.1).
module t;
  class C;
    rand int x;
    // `local::this` is the handle of the object whose method makes the call.
    function int mine(C o);
      return o.randomize() with { if (this == local::this) x == 1; else x == 2; };
    endfunction
  endclass
  C c, same, other;
  int ret;
  initial begin
    c = new;
    other = new;
    same = c;
    ret = c.randomize() with { if (this == same) x == 1; else x == 2; };
    $display("same: %0d, %0d", ret, c.x);
    ret = c.randomize() with { if (other == this) x == 1; else x == 2; };
    $display("other: %0d, %0d", ret, c.x);
    ret = c.randomize() with { this != null -> x == 3; };
    $display("null: %0d, %0d", ret, c.x);
    ret = c.mine(other);
    $display("caller's this: %0d, %0d", ret, other.x);
    ret = c.mine(same);
    $display("caller's this: %0d, %0d", ret, c.x);
  end
endmodule
