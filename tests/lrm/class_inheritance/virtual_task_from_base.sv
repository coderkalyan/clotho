// 8.20, 8.22, 13.3: a base class task that enables a virtual task waits for the
// object's version; overlapping calls keep their own object and arguments.
module t;
  virtual class Base;
    int id;
    function new(int id);
      this.id = id;
    endfunction
    pure virtual task t(int x);
    task go(int x);
      t(x);
      $display("%0d go %0d", $time, id);
    endtask
  endclass

  class Der extends Base;
    function new(int id);
      super.new(id);
    endfunction
    virtual task t(int x);
      #(x);
      $display("%0d der %0d x %0d", $time, id, x);
    endtask
  endclass

  class Twice extends Base;
    function new(int id);
      super.new(id);
    endfunction
    virtual task t(int x);
      #(x * 2);
      $display("%0d twice %0d x %0d", $time, id, x);
    endtask
  endclass

  initial begin
    Der a;
    Der b;
    Twice c;
    a = new(1);
    b = new(2);
    c = new(3);
    fork
      a.go(3);
      b.go(5);
      c.go(4);
    join
    $display("%0d joined", $time);
  end
endmodule
