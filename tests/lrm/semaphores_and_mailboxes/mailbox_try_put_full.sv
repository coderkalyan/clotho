// 15.4.4: try_put() places the message and returns a positive integer if the
// mailbox is not full; otherwise it returns 0 and places nothing.
module top;
  mailbox #(int) m = new(2);
  int v;

  initial begin
    for (int i = 1; i <= 3; i++)
      $display("try_put(%0d): %0d", i, m.try_put(i) > 0);
    $display("num: %0d", m.num());
    m.get(v);
    $display("got %0d", v);
    v = 4;
    $display("try_put(4): %0d", m.try_put(v) > 0);
    m.get(v);
    $display("got %0d", v);
    m.get(v);
    $display("got %0d", v);
  end
endmodule
