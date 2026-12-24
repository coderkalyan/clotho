// 8.19: an instance constant is assigned only once.
module t;
  class Base;
    const int id;
    function new(int n);
      id = n; id = n + 1;
    endfunction
  endclass
endmodule
