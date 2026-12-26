// Values of weight 0 and values that are not in the set are excluded like by a constraint. The
// call fails if the other constraints leave only those (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    int want;
    constraint c { x dist {0 := 0, 1 := 1, 2 := 1}; x == want; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.want = 1;
    ret = c.randomize();
    $display("weight 1: returned %0d", ret);
    c.want = 0;
    ret = c.randomize();
    $display("weight 0: returned %0d", ret);
    c.want = 3;
    ret = c.randomize();
    $display("not in the set: returned %0d", ret);
  end
endmodule
