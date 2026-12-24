// 8.20: an override shall have the qualifiers of the prototype, which include its
// encapsulation; it shall not make a protected method public.
module t;
  class Base;
    protected virtual function int by_access(); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_access(); return 2; endfunction
  endclass
endmodule
