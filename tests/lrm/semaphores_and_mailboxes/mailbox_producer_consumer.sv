// 15.4: a producer and a consumer that block on each other within one time step
// pass every message through a mailbox of one.
module top;
  mailbox #(int) m = new(1);
  int v;

  initial
    for (int i = 1; i <= 5; i++) m.put(i);

  initial
    repeat (5) begin
      m.get(v);
      $display("got %0d", v);
    end
endmodule
