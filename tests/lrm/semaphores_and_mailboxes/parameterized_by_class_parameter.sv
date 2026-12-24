// 15.4.9: the message type can be a type parameter of the enclosing class, with
// a different value in each specialization.
module top;
  class channel #(type T = int);
    mailbox #(T) m = new;

    task send(T item);
      m.put(item);
    endtask

    task receive(output T item);
      m.get(item);
    endtask
  endclass

  channel #(string) strings = new;
  channel #(int) ints = new;
  string s;
  int i;

  initial begin
    strings.send("text");
    ints.send(-12);
    strings.receive(s);
    ints.receive(i);
    $display("%s %0d", s, i);
  end
endmodule
