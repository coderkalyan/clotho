// A variable of the caller has the value that pre_randomize() gave it, with and without
// local:: (18.6.2, 18.7).
module t;
  int lim = 3;

  class C;
    rand bit [15:0] x;

    function void pre_randomize();
      lim = lim + 5;
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == lim; };
    $display("lim: %0d, %0d", ret, c.x);
    ret = c.randomize() with { x == local::lim; };
    $display("local::lim: %0d, %0d", ret, c.x);
  end
endmodule
