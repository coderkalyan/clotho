// 7.8.5: an event, which has the equality operator, is a legal index type.
module top;
  int a[event];
  event e1, e2, e3;
  initial begin
    e3 = e1;
    a[e1] = 1;
    a[e2] = 2;
    $display("num %0d alias %0d", a.num(), a[e3]);
  end
endmodule
