// Handles held in containers can be called through, passed on and returned.
interface bus;
  int x = 0;

  task automatic put(int k);
    #1 x = k;
  endtask

  function int get();
    return x;
  endfunction
endinterface

module top;
  class env;
    virtual bus q[$];

    function void add(virtual bus h);
      q.push_back(h);
    endfunction

    task number();
      foreach (q[i]) q[i].put(i + 1);
    endtask

    function virtual bus first();
      return q[0];
    endfunction
  endclass

  bus a();
  bus b();
  bus c();
  env e;
  virtual bus da[];
  virtual bus aa[string];
  virtual bus h;
  mailbox #(virtual bus) mb;

  task write9(virtual bus t);
    t.x = 9;
  endtask

  initial begin
    e = new;
    e.add(a);
    e.add(b);
    e.number();
    $display("queue property %0d %0d %0d", a.x, b.x, c.x);
    da = new[3];
    da[1] = c;
    da[1].put(7);
    $display("dynamic array %0d", c.x);
    aa["c"] = c;
    $display("associative array %0d", aa["c"].get());
    write9(e.q[1]);
    $display("element as argument %0d", b.x);
    mb = new;
    h = b;
    mb.put(h);
    h = null;
    mb.get(h);
    h.x += 1;
    $display("mailbox %0d", b.x);
    h = e.first();
    $display("returned element %b", h == a);
  end
endmodule
