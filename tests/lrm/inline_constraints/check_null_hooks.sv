// randomize(null) with calls pre_randomize(), then checks the block with the values that the
// hook left, then calls post_randomize() if the check succeeds (18.6.2, 18.6.3, 18.7,
// 18.11.1).
module t;
  int lim;

  class C;
    rand bit [15:0] x;

    function void pre_randomize();
      lim = 8;
      $display("pre");
    endfunction

    function void post_randomize();
      $display("post");
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 8;
    lim = 0;
    ret = c.randomize(null) with { x == lim; };
    $display("returned %0d: %0d", ret, c.x);
    c.x = 7;
    lim = 7;
    ret = c.randomize(null) with { x == lim; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
