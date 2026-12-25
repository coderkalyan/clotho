// 8.19: a constant with an initial value cannot be assigned, not even in the
// constructor.
module t;
  class Base;
    const int limit = 100;
    function new(int n);
      limit = n;
    endfunction
  endclass
endmodule
