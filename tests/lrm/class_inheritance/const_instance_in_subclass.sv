// 8.19: an instance constant is assigned in the constructor of its own class, not in
// that of a subclass.
module t;
  class Base;
    const int id;
  endclass

  class Derived extends Base;
    function new(int n);
      id = n;
    endfunction
  endclass
endmodule
