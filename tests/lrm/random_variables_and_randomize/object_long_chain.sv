// 18.5.8: the set of objects includes all that can be reached from the starting
// object, here a list of 100000. The two values of a 1-bit randc variable
// alternate within an iteration (18.4.2), so the second call changes every one.
class Node;
  randc bit c;
  bit old;
  rand Node next;
endclass

module top;
  Node head, n;
  int ok, changed;

  initial begin
    repeat (100000) begin
      n = new;
      n.next = head;
      head = n;
    end
    ok += head.randomize();
    for (n = head; n != null; n = n.next) n.old = n.c;
    ok += head.randomize();
    for (n = head; n != null; n = n.next)
      if (n.c != n.old) changed++;
    $display("ok=%0d changed=%0d", ok, changed);
  end
endmodule
