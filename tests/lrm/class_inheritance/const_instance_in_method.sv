// 8.19: an instance constant can only be assigned in the constructor.
module t;
  class Base;
    const int id;
    function new(int n);
      id = n;
    endfunction
    function void change();
      id = 50;
    endfunction
  endclass
endmodule
