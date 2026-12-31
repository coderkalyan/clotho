// 11.4.11: only the chosen operand of ?: is evaluated, so a cast in the other one that does not fit is no error.
module top;
  class Node;
    byte a = 1;
    byte b = 2;
    shortint c = 3;
    Node next;
  endclass
  Node n = new;
  byte q [$] = '{1, 2, 3, 4, 5};
  initial begin
    n.next = new;
    $display("%0d", n.next == null ? int'(n) : 4);
    $display("%0d", q.size() == 4 ? int'(q) : 5);
    n.next = null;
    $display("%h", n.next == null ? int'(n) : 4);
    void'(q.pop_back());
    $display("%h", q.size() == 4 ? int'(q) : 5);
  end
endmodule
