// A block that restricts nothing changes neither the hooks of a call nor what a failing
// call does (18.6.1, 18.6.2, 18.6.3, 18.7), and a call with one repeats its values from
// the same seed (18.14.2).
module t;
  class C;
    rand bit [15:0] x;
    bit [15:0] floor;
    constraint above { x > floor; }
    function void pre_randomize();
      $write("pre ");
    endfunction
    function void post_randomize();
      $write("post ");
    endfunction
  endclass

  C c;
  int ret;
  bit [15:0] first, kept;

  initial begin
    c = new;
    ret = c.randomize();
    $display("plain %0d", ret);
    ret = c.randomize() with { 1; };
    $display("with %0d", ret);
    c.srandom(7);
    ret = c.randomize() with { 1; };
    first = c.x;
    c.srandom(7);
    ret = c.randomize() with { 1; };
    $display("repeats %0d", c.x == first);
    c.floor = 16'hffff;
    kept = c.x;
    ret = c.randomize();
    $display("plain fails %0d %0d", ret, c.x == kept);
    ret = c.randomize() with { 1; };
    $display("with fails %0d %0d", ret, c.x == kept);
  end
endmodule
