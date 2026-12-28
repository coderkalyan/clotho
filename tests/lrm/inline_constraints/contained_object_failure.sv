// If the block cannot be satisfied, a contained object keeps its values too and its
// post_randomize() is not called (18.5.8, 18.6.3, 18.7).
module t;
  class Inner;
    rand bit [15:0] v;
    int pre, post;
    constraint fixed { v == 9; }

    function void pre_randomize();
      pre++;
    endfunction

    function void post_randomize();
      post++;
    endfunction
  endclass

  class Outer;
    rand bit [15:0] x;
    rand Inner inner;
    constraint low { x < 10; }
  endclass

  Outer outer;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    outer.x = 6;
    outer.inner.v = 77;
    ret = outer.randomize() with { x == 50; };
    $display("returned %0d: outer %0d, inner %0d", ret, outer.x, outer.inner.v);
    $display("inner hooks: %0d %0d", outer.inner.pre, outer.inner.post);
  end
endmodule
