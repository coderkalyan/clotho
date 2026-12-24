// 8.17: default shall not be used if a default value of the superclass constructor
// refers to a local member.
module t;
  class Base;
    local static int seed = 3;
    int v;
    function new(int a = seed);
      v = a;
    endfunction
  endclass

  class Other extends Base;
    function new(default); endfunction
  endclass
endmodule
