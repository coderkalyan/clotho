// 8.29, 8.30.3: a weak reference is not cleared while any class handle refers
// to the object, be it in another object, a queue or an associative array. The
// garbage invites the simulator to reclaim memory; no amount guarantees that it
// does.
class Junk;
  int data[1024];
endclass

class Leaf;
  int v;
endclass

class Holder;
  Leaf leaf;
  Holder next;
endclass

module top;
  Holder root;
  Leaf q[$];
  Leaf aa[int];
  Leaf t;
  Junk junk;
  weak_reference #(Leaf) w1, w2, w3;
  initial begin
    root = new;
    root.next = new;
    t = new;
    root.next.leaf = t;
    w1 = new(t);
    t = new;
    q.push_back(t);
    w2 = new(t);
    t = new;
    aa[4] = t;
    w3 = new(t);
    t = null;
    repeat (10) begin
      #1;
      repeat (1000) junk = new;
    end
    $display("in an object %0d", w1.get() == root.next.leaf);
    $display("in a queue %0d", w2.get() == q[0]);
    $display("in an array %0d", w3.get() == aa[4]);
  end
endmodule
