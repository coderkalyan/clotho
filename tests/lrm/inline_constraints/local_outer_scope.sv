// local:: begins the name resolution in the scope of the call. A name that is not declared
// there is found in the scopes around it (18.7).
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  int lim = 200;

  function automatic int run(C c);
    return c.randomize() with { x == local::lim; };
  endfunction

  C c;
  int ret;

  initial begin
    c = new;
    ret = run(c);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
