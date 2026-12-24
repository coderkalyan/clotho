// 15.4.4, 15.4.5: a message placed by try_put() unblocks a waiting get().
module top;
  mailbox #(int) m = new;
  int v, sent = 7;
  int returned_at = -1;

  initial begin
    m.get(v);
    returned_at = $time;
  end

  initial begin
    #5 $display("try_put: %0d", m.try_put(sent) > 0);
    #5 $display("get returned at %0d with %0d", returned_at, v);
  end
endmodule
