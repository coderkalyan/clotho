// If all weights are 0, all values are excluded and the call fails (18.5.3, 18.6.3).
module t;
  class C;
    rand bit [1:0] x;
    int w;
    constraint c { x dist {0 := w, [1:3] :/ w}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 2;
    c.w = 0;
    ret = c.randomize();
    $display("all 0: returned %0d x=%0d", ret, c.x);
    c.w = 1;
    ret = c.randomize();
    $display("all 1: returned %0d", ret);
  end
endmodule
