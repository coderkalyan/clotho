// An access through a null handle of the caller is an evaluation error: the call returns 0,
// the object keeps its values and post_randomize() is not called. A later call is not
// affected (18.5.12, 18.6.3, 18.7).
module t;
  class Cfg;
    int lim = 0;
  endclass

  class C;
    rand bit [15:0] x, other;

    function void post_randomize();
      $display("post");
    endfunction
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    c.other = 77;
    ret = c.randomize() with { x == cfg.lim; other == 3; };
    $display("null: %0d, %0d %0d", ret, c.x, c.other);
    cfg = new;
    ret = c.randomize() with { x == cfg.lim; other == 3; };
    $display("object: %0d, %0d %0d", ret, c.x, c.other);
  end
endmodule
