// pre_randomize() runs before the solver, so the constraints use the state that it sets
// (18.6.2).
module t;
  class C;
    rand bit [7:0] x;
    int lim = 100;
    constraint c { x == lim; }

    function void pre_randomize();
      lim = lim + 50;
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
