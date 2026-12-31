// disable soft accepts names with this and super. super.x is the variable of the base class, also if
// the derived class has its own x, whose soft constraint stays (18.5.13.2, Syntax 18-2, 8.15).
module t;
  class B;
    rand bit [1:0] x;
    constraint b { soft x == 1; }
  endclass

  class D extends B;
    rand bit [1:0] x, y;
    constraint d {
      soft x == 2;
      soft y == 1;
      disable soft super.x;
      disable soft this.y;
    }
  endclass

  B b;
  D d;
  bit failed, wrong_own;
  bit [3:0] seen_super, seen_this;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    b = d;
    repeat (500) begin
      if (d.randomize() != 1) failed = 1;
      seen_super[b.x] = 1;
      seen_this[d.y] = 1;
      if (d.x != 2) wrong_own = 1;
    end
    verdict("calls", !failed);
    verdict("super.x", seen_super == 4'b1111);
    verdict("this.y", seen_this == 4'b1111);
    verdict("own x", !wrong_own);
  end
endmodule
