// 15.3.3, 15.4.5 with 9.4.2: a process blocked in get() waits for the key or the
// message only, not for the event control that started the always procedure.
// The edge of clk at 3 finds both processes blocked and resumes neither.
module top;
  semaphore s = new;
  mailbox #(int) m = new;
  bit clk;
  int v, sent = 7;

  always @(posedge clk) begin
    s.get();
    $display("key at %0d", $time);
  end

  always @(posedge clk) begin
    m.get(v);
    $display("message %0d at %0d", v, $time);
  end

  initial begin
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 s.put();
    #1 m.put(sent);
    #1 clk = 0;
    #1 clk = 1;
    #1 s.put();
    #1 m.put(sent);
  end
endmodule
