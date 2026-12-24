// 15.2, 15.3.1, 15.4.1: semaphore and mailbox are classes. A variable holds a
// handle: null until new() returns one, and shared by assignment.
module top;
  semaphore s1, s2;
  mailbox #(int) m1, m2;
  int v = 5;

  initial begin
    $display("null: %0d %0d", s1 == null, m1 == null);

    s1 = new(1);
    s2 = s1;
    $display("s2 takes the key: %0d", s2.try_get() > 0);
    $display("s1 has it still: %0d", s1.try_get() > 0);

    m1 = new;
    m2 = m1;
    m2.put(v);
    $display("m1 holds: %0d", m1.num());

    m1 = new;
    $display("new m1 holds: %0d", m1.num());
    $display("m2 holds: %0d", m2.num());
  end
endmodule
