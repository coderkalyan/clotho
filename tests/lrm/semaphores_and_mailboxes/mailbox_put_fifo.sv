// 15.4.3, 15.4.5: processes blocked in put() place their messages in the order
// in which they arrived, one for each message removed.
module top;
  mailbox #(int) m = new(1);
  int v;

  initial #3 m.put(int'(30));
  initial #1 m.put(int'(10));
  initial #2 m.put(int'(20));

  initial begin
    m.put(int'(0));
    #4;
    repeat (4) begin
      m.get(v);
      #1 $display("got %0d, num %0d", v, m.num());
    end
  end
endmodule
