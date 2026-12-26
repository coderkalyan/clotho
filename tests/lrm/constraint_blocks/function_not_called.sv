// A function is not called for a constraint that a guard eliminates or whose block is inactive. A
// call would use the null handle (18.5.11, 18.5.12, 18.9; ruling 7 of completion-details).
module t;
  class P;
    bit [3:0] v = 9;
  endclass

  class C;
    P p;
    rand bit [3:0] x;
    function bit [3:0] get(P q);
      return q.v;
    endfunction
    constraint guarded { if (p != null) x == get(p); }
    constraint inactive { x == get(p); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.inactive.constraint_mode(0);
    ret = c.randomize();
    $display("null returned %0d", ret);
    c.p = new;
    ret = c.randomize();
    $display("object returned %0d: x=%0d", ret, c.x);
  end
endmodule
