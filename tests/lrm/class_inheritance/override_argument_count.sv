// 8.20: the prototype fixes the number of arguments; one with a default is no
// exception.
module t;
  class Base;
    virtual function int by_count(int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_count(int a, int b = 0); return 2; endfunction
  endclass
endmodule
