// 9.2.2.2.1, 9.2.2.2.2: always_comb may call a task that blocks, its own or a
// built-in one, and waits there. The restriction on statements that block stops
// at a task call. The clauses leave this open; it is a ruling.
module top;
  int a = 5;
  int y, z;
  mailbox #(int) m = new;

  task inner();
    #1;
  endtask

  task outer(int x);
    inner();
    y = x;
  endtask

  always_comb outer(a);
  always_comb m.get(z);

  initial begin
    #2 $display("task, first call: y=%0d", y);
    a = 6;
    #2 $display("task, second call: y=%0d", y);
    m.put(7);
    #1 $display("mailbox get: z=%0d", z);
  end
endmodule
