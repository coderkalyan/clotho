// In a bound of a queue slice, $ is the index of the last element (7.10), as it is at the call.
// In an empty queue it is -1, so every slice below is empty then. With one element, q[$-1:$] is
// q[-1:0], which is q[0:0] (7.10.1).
module t;
  class C;
    rand int from_1, last_two, last, all_but_last;
    int q[$];
    constraint c {
      from_1 == q[1:$].sum();
      last_two == q[$-1:$].sum();
      last == q[$:$].sum();
      all_but_last == q[0:$-1].sum();
    }
  endclass

  C c;

  task automatic show();
    int ret;
    ret = c.randomize();
    $display("size %0d returned %0d: %0d %0d %0d %0d", c.q.size(), ret,
             c.from_1, c.last_two, c.last, c.all_but_last);
  endtask

  initial begin
    c = new;
    c.q = {1, 2, 4, 8};
    show();
    c.q = {1};
    show();
    c.q = {};
    show();
  end
endmodule
