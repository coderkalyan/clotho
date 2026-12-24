// 15.3.3, 15.4.5, 15.4.7 with 9.7: four processes wait, two are served, and the
// second is killed in the same time step. The LRM leaves open whether the
// second takes its key or message before it dies, and so whether the third is
// served. In no case may the third stay blocked while a key or a message is
// there for it, nor may the fourth be served.
module top;
  semaphore s = new;
  mailbox #(int) m = new;
  process s_proc [4];
  process m_proc [4];
  bit returned [4];
  int got [4];
  int r;

  initial
    for (int i = 0; i < 4; i++)
      fork
        automatic int k = i;
        begin
          s_proc[k] = process::self();
          #(k + 1) s.get();
          returned[k] = 1;
        end
        begin
          m_proc[k] = process::self();
          #(k + 1) m.get(got[k]);
        end
      join_none

  initial begin
    #10 s.put(2);
    s_proc[1].kill();
    m.put(int'(1));
    m.put(int'(2));
    m_proc[1].kill();

    #1 r = s.try_get();
    $display("semaphore, first returned: %0d", returned[0]);
    $display("semaphore, third blocked with a key there: %0d", !returned[2] && r > 0);
    $display("semaphore, fourth returned: %0d", returned[3]);
    r = m.num();
    $display("mailbox, first got: %0d", got[0]);
    $display("mailbox, third blocked with a message there: %0d", got[2] == 0 && r > 0);
    $display("mailbox, fourth got: %0d", got[3]);
  end
endmodule
