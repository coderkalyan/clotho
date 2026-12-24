// 15.4.3, 15.4.6: the room made by try_get() unblocks a waiting put().
module top;
  mailbox #(int) m = new(1);
  int r, v;
  int returned_at = -1;

  initial begin
    for (int i = 1; i <= 2; i++) m.put(i);
    returned_at = $time;
  end

  initial begin
    #5 r = m.try_get(v);
    $display("try_get: %0d, %0d", r > 0, v);
    #5 $display("put returned at %0d", returned_at);
    m.get(v);
    $display("get: %0d", v);
  end
endmodule
