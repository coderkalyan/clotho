// 18.5.8: the set of objects includes all that can be reached from the starting
// object, here a list of 100000. The two values of a 1-bit randc variable
// alternate within an iteration (18.4.2), so the second call changes every one.
// Each call runs the hooks of every object once (18.6.2): post_randomize() over the
// long list, pre_randomize() over a shorter one, as its cost in Clotho grows with
// the square of the length of a chain. The LRM sets no limit.
class Node;
  randc bit c;
  bit old;
  rand Node next;
  int post;
  function void post_randomize();
    post++;
  endfunction
endclass

class Hooked extends Node;
  int pre;
  function void pre_randomize();
    pre++;
  endfunction
endclass

module top;
  Node head, n;
  Hooked first, h;
  int ok, changed, posts, pres;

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
    for (n = head; n != null; n = n.next) posts += n.post;
    $display("ok=%0d changed=%0d post=%0d", ok, changed, posts);

    repeat (2000) begin
      h = new;
      h.next = first;
      first = h;
    end
    ok = first.randomize();
    ok += first.randomize();
    for (n = first; n != null; n = n.next) begin
      void'($cast(h, n));
      pres += h.pre;
    end
    $display("ok=%0d pre=%0d", ok, pres);
  end
endmodule
