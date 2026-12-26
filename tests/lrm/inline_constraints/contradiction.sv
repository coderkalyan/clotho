// An inline block that contradicts the class makes the call fail: all random variables keep
// their values and post_randomize() is not called. The next call is not affected (18.6.3,
// 18.7).
module t;
  class C;
    rand bit [15:0] x, other;
    constraint high { x > 100; }

    function void post_randomize();
      $display("post");
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    c.other = 77;
    ret = c.randomize() with { x < 50; };
    $display("returned %0d: %0d %0d", ret, c.x, c.other);
    ret = c.randomize() with { x == 200; other == 3; };
    $display("returned %0d: %0d %0d", ret, c.x, c.other);
  end
endmodule
