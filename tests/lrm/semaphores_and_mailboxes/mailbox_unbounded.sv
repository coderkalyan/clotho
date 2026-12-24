// 15.4.1, 15.4.4: a mailbox is unbounded by default and with a bound of 0. It
// is never full.
module top;
  mailbox #(int) by_default = new;
  mailbox #(int) by_zero = new(0);

  initial begin
    for (int i = 0; i < 1000; i++) by_default.put(i);
    $display("new: %0d", by_default.num());
  end

  initial begin
    int v;
    #1;
    v = 0;
    $display("new(0), try_put: %0d", by_zero.try_put(v) > 0);
    for (int i = 1; i < 1000; i++) by_zero.put(i);
    $display("new(0): %0d", by_zero.num());
  end
endmodule
