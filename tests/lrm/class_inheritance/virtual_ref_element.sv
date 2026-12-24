// 8.20, 13.5.2: a ref formal of a virtual method refers to a variable or to an element of
// a queue, whichever class the method that runs belongs to.
module t;
  class Base;
    virtual function void add(ref int r);
      r = r + 1;
    endfunction
  endclass

  class Derived extends Base;
    virtual function void add(ref int r);
      r = r + 2;
    endfunction
  endclass

  initial begin
    Base b, d;
    Derived obj;
    int q[$];
    int v;
    q.push_back(5);
    v = 1;
    b = new;
    obj = new;
    d = obj;
    b.add(v);
    d.add(q[0]);
    $display("variable %0d, element %0d", v, q[0]);
    b.add(q[0]);
    d.add(v);
    $display("variable %0d, element %0d", v, q[0]);
  end
endmodule
