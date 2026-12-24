// 8.20: a task has no return type to match that of the function it would override.
module t;
  class Base;
    virtual function int by_name(int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual task by_name(int a); endtask
  endclass
endmodule
