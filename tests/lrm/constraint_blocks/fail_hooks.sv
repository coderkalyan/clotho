// A call that fails runs pre_randomize() but not post_randomize(). A later call can
// succeed, and post_randomize() then sees the new value (18.6.2, 18.6.3).
module t;
  class C;
    rand bit [7:0] x;
    int lim;
    constraint c { x == lim; }

    function void pre_randomize();
      $display("pre");
    endfunction

    function void post_randomize();
      $display("post x=%0d", x);
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.lim = 300;
    ret = c.randomize();
    $display("returned %0d", ret);
    c.lim = 200;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
