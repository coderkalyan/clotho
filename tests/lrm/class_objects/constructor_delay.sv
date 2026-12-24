// 8.7: a constructor is a function and shall be nonblocking.
class C;
  int x;
  function new();
    #1 x = 5;
  endfunction
endclass

module top;
  C c;
endmodule
