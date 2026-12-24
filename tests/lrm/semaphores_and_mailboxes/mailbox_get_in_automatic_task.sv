// 15.4.5 with 13.3.1 and 13.3.2: each activation of an automatic task has its own
// variables, so two that are blocked in the same get() receive separately. The
// delay lets the second message arrive before the first is printed.
module top;
  mailbox #(int) m = new;

  task automatic receive(int id);
    int v;
    m.get(v);
    #5 $display("%0d got %0d", id, v);
  endtask

  initial #1 receive(1);
  initial #2 receive(2);

  initial begin
    #3 m.put(int'(10));
    #1 m.put(int'(20));
  end
endmodule
