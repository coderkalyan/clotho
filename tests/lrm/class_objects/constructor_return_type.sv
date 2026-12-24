// 8.7: a constructor has no return type, not even void.
class C;
  int x;
  function void new(); endfunction
endclass

module top;
  C c;
endmodule
