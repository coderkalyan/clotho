// index returns the declared index of the element, not its position (7.12.4).
module top;
  int a[12:10] = '{1, 2, 3};
  int r[$];
  initial begin
    r = a.find(x) with (x.index == 12);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
