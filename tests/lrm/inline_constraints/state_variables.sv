// A property that is not rand and a variable of the caller are state variables: the call
// fails rather than change them (18.5.8, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int v = 5;
    constraint high { x > 100; }
  endclass

  C c;
  int lim = 50;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == v; };
    $display("property: %0d, %0d", ret, c.v);
    ret = c.randomize() with { x < lim; };
    $display("caller: %0d, %0d", ret, lim);
  end
endmodule
