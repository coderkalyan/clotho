// 7.12.2: with no element there is no key to evaluate; one element stays as it is.
module top;
  class Node;
    int id;
  endclass
  int q[$];
  int d[];
  Node h[$];
  int one[$] = '{42};
  initial begin
    q.sort();
    q.rsort();
    q.reverse();
    q.shuffle();
    d.sort();
    d.rsort();
    d.reverse();
    d.shuffle();
    h.sort() with (item.id);
    h.rsort() with (item.id);
    $display("empty: queue %0d dynamic %0d keyed %0d", q.size(), d.size(), h.size());
    one.sort();
    one.rsort();
    one.reverse();
    one.shuffle();
    $display("one: size %0d value %0d", one.size(), one[0]);
  end
endmodule
