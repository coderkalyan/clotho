// A port can be a queue, a dynamic array or a class handle.
class item;
  int v;
endclass

module m(ref int q [$], ref int d [], input var item h);
  task act();
    q.push_back(3);
    d[1] = 8;
  endtask
endmodule

module top;
  int q [$];
  int d [];
  item h;
  m u(.q(q), .d(d), .h(h));
  initial begin
    q.push_back(1);
    d = new[2];
    h = new;
    h.v = 5;
    #1;
    u.act();
    $display("queue %0d elements, last %0d", q.size(), q[1]);
    $display("dynamic array %0d elements, last %0d", u.d.size(), d[1]);
    $display("handle %0d", u.h.v);
    h = new;
    h.v = 6;
    #1;
    $display("handle %0d", u.h.v);
  end
endmodule
