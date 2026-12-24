// 15.4.2, 15.4.3: put() blocks once the mailbox holds bound messages and
// returns in the time step in which get() makes room. A message whose put()
// is blocked is not in the mailbox.
module top;
  mailbox #(int) m = new(2);
  int second_at = -1, third_at = -1;
  int v;

  initial begin
    for (int i = 1; i <= 2; i++) m.put(i);
    second_at = $time;
    m.put(int'(3));
    third_at = $time;
  end

  initial begin
    #5 $display("second put returned at %0d", second_at);
    $display("third put returned at %0d", third_at);
    $display("num: %0d", m.num());
    m.get(v);
    $display("got %0d", v);
    #5 $display("third put returned at %0d", third_at);
    $display("num: %0d", m.num());
    m.get(v);
    $display("got %0d", v);
    m.get(v);
    $display("got %0d", v);
  end
endmodule
