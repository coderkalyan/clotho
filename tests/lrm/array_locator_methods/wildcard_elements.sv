// The locators that return elements accept a wildcard index; its order is numerical (7.12.1, 7.8.1).
module top;
  int w[*];
  int r[$];
  initial begin
    w[8] = 20;
    w[3] = 10;
    w[5] = 30;
    w[1] = 2;
    r = w.find(x) with (x > 15);
    $display("find: size %0d", r.size());
    r = w.find_first(x) with (x > 5);
    $display("find_first %0d", r[0]);
    r = w.find_last(x) with (x > 5);
    $display("find_last %0d", r[0]);
    r = w.min();
    $display("min %0d", r[0]);
    r = w.max();
    $display("max %0d", r[0]);
    r = w.unique();
    $display("unique: size %0d", r.size());
  end
endmodule
