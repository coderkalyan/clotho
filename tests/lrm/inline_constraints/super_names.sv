// In the block of super.randomize() a name starts in the base class and then in the scope of
// the calling method, and a variable found the second way is random in the call all the same
// (8.15, 18.5.8, 18.7, 18.7.1).
module t;
  class H;
    rand int x;
  endclass

  class J extends H;
    rand int x; // hides H's x
    rand int y;
    constraint k {
      super.x inside {[0:9]};
      x inside {[20:29]};
      y inside {[0:9]};
    }
    function int by_super();
      return super.randomize() with { x == 5; y == 7; };
    endfunction
    function int by_this();
      return this.randomize() with { x == 5; y == 7; }; // here x is J's: no solution
    endfunction
  endclass

  class P;
    rand int x;
    constraint c { x inside {[0:9]}; }
  endclass

  class Q extends P;
    rand int y;
    constraint e { y == x; x inside {[6:7]}; }
    function int by_super(int y);
      return super.randomize() with { x < y; }; // P has no y: the argument
    endfunction
    function int by_this(int y);
      return this.randomize() with { x < y; }; // the property, which equals x
    endfunction
  endclass

  J j;
  H h;
  Q q;
  int ret;

  initial begin
    j = new;
    h = j;
    ret = j.by_super();
    $display("%0d %0d %0d", ret, h.x, j.y);
    ret = j.by_this();
    $display("%0d", ret);
    q = new;
    ret = q.by_super(8);
    $display("%0d %0d %0d", ret, q.x inside {[6:7]}, q.y == q.x);
    ret = q.by_this(8);
    $display("%0d", ret);
  end
endmodule
