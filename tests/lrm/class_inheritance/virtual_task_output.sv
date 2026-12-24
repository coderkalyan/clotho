// 8.20, 13.5: the output of a virtual task that consumes time reaches the caller when
// the task of the object returns.
module t;
  class Base;
    virtual task get(output int v);
      v = 1;
    endtask
  endclass

  class Derived extends Base;
    int stored = 42;
    virtual task get(output int v);
      #3;
      v = stored;
    endtask
  endclass

  initial begin
    Base b;
    Derived d;
    int v;
    b = new;
    b.get(v);
    $display("%0d base %0d", $time, v);
    d = new;
    b = d;
    b.get(v);
    $display("%0d derived %0d", $time, v);
  end
endmodule
