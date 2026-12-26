// The result of a function without random arguments is a state variable, so a condition with it is
// a guard. It prevents the access through the null handle (18.5.11, 18.5.12).
module t;
  class P;
    bit [3:0] v = 9;
  endclass

  class C;
    P p;
    rand bit [3:0] x;
    function bit present(P q);
      return q != null;
    endfunction
    constraint c {
      if (present(p)) x == p.v;
      else x == 1;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("null returned %0d: x=%0d", ret, c.x);
    c.p = new;
    ret = c.randomize();
    $display("object returned %0d: x=%0d", ret, c.x);
  end
endmodule
