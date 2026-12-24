// 10.4.2, 6.21: an object's property is not an automatic variable, even when the
// handle or method that reaches it is, so it is a legal nonblocking target. Each
// execution updates the object its own handle referred to, and wakes its waiters.
module top;
  class C;
    int x;
    string s;
    int arr [0:1];
    function void set(int v);
      x <= v;
    endfunction
  endclass

  task automatic put(C h, int v, string t);
    h.x <= v;
    h.s <= t;
    h.arr[1] <= v * 2;
  endtask

  C p = new;
  C q = new;

  initial begin
    #1;
    put(p, 3, "three");
    put(q, 5, "five");
    #1;
    $display("p x=%0d s=%s arr=%0d %0d", p.x, p.s, p.arr[0], p.arr[1]);
    $display("q x=%0d s=%s arr=%0d %0d", q.x, q.s, q.arr[0], q.arr[1]);
    p.set(7);
    $display("set returned x=%0d", p.x);
    #1 $display("set x=%0d", p.x);
  end

  initial begin
    @(q.x);
    $display("woken t=%0d x=%0d", $time, q.x);
  end
endmodule
