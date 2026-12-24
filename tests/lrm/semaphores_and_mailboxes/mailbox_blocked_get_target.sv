// 15.4.5, 13.5.2: get() receives a reference to its argument when it is called.
// A change to the index or to the handle while get() is blocked does not move
// the target.
module top;
  class holder;
    int n;
  endclass

  mailbox #(int) m = new;
  mailbox #(int) k = new;
  int a [2];
  int i = 0;
  holder first, second, h;
  int sent = 7;

  initial m.get(a[i]);

  initial begin
    first = new;
    second = new;
    h = first;
    k.get(h.n);
  end

  initial begin
    #1 i = 1;
    h = second;
    #1 m.put(sent);
    k.put(sent);
    #1 $display("element: a[0] = %0d, a[1] = %0d", a[0], a[1]);
    $display("property: first %0d, second %0d", first.n, second.n);
  end
endmodule
