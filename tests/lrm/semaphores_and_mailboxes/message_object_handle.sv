// 15.4.3: a message can be an object handle. The handle is passed, not a copy
// of the object, and it can be null.
module top;
  class packet;
    int n;
  endclass

  mailbox m = new;
  packet p, q;

  initial begin
    p = new;
    p.n = 1;
    m.put(p);
    p.n = 2;
    m.get(q);
    $display("same object: %0d", q == p);
    $display("n: %0d", q.n);

    p = null;
    m.put(p);
    m.get(q);
    $display("null: %0d", q == null);
  end
endmodule
