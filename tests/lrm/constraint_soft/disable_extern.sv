// A disable soft in an external block has the priority of the prototype. One with a prototype before
// the soft constraints discards nothing, wherever its block stands (18.5.13.1, 18.5.13.2, 18.5.1).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint before_it;
    constraint values { soft x == 1; soft y == 1; }
    constraint after_it;
  endclass

  constraint C::after_it { disable soft y; }
  constraint C::before_it { disable soft x; }

  C c;
  bit failed, wrong_x;
  bit [3:0] seen_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 1) wrong_x = 1;
      seen_y[c.y] = 1;
    end
    verdict("calls", !failed);
    verdict("earlier prototype", !wrong_x);
    verdict("later prototype", seen_y == 4'b1111);
  end
endmodule
