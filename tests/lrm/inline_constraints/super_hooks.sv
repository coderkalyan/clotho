// super.randomize() runs the hooks of the object's own class, and super.rand_mode() is that
// of the whole object (18.6.2, 18.8).
module t;
  class K;
    rand int x;
    function void pre_randomize();
      $display("K pre");
    endfunction
    function void post_randomize();
      $display("K post");
    endfunction
  endclass

  class L extends K;
    rand int y;
    function void pre_randomize();
      $display("L pre");
    endfunction
    function void post_randomize();
      super.post_randomize();
      $display("L post");
    endfunction
    function int drawn();
      return super.randomize() with { x == 1; };
    endfunction
    function int switched_off();
      super.rand_mode(0);
      return super.randomize() with { x == 1; };
    endfunction
  endclass

  L l;
  int ret;

  initial begin
    l = new;
    ret = l.drawn();
    $display("%0d %0d", ret, l.x);
    l.x = 3;
    l.y = 4;
    ret = l.switched_off();
    $display("%0d %0d %0d %0d", ret, l.x, l.y, l.y.rand_mode());
  end
endmodule
