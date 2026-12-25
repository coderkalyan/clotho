// 11.2.2, 11.4.5, 7.10: fixed-size arrays of queues are compared queue by queue, the empty
// ones included.
module top;
  int a[2][$], b[2][$];

  initial begin
    a[0] = '{1, 2};
    b[0] = '{1, 2};
    $display("same %b %b", a == b, a === b);
    b[1].push_back(7);
    $display("second queue %b %b", a == b, a === b);
  end
endmodule
