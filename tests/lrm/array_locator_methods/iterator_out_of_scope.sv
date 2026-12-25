// The scope of the iterator is the with expression, so it is unknown after the call (7.12).
module top;
  int y;
  int q[$] = '{3, 1};
  int r[$];
  initial begin
    r = q.find(x) with (x > 1);
    y = x;
    $display("size %0d value %0d", r.size(), r[0]);
    $display("outer %0d", y);
  end
endmodule
