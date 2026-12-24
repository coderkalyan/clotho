// 9.4.2: p.next.value changes with the last object's value and with either
// handle on the path to it.
class Node;
  int value;
  Node next;
endclass

module top;
  Node p, n, other;

  initial begin
    p = new;
    p.next = new;
    n = new;
    n.value = 3;
    other = new;
    other.next = new;
    other.next.value = 9;
    fork
      forever @(p.next.value) $display("change at %0d", $time);
      begin
        #1 p.next.value = 1;
        #1 p.next = n;
        #1 n.value = 4;
        #1 p = other;
      end
    join
  end
endmodule
