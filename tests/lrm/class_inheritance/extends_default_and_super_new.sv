// 8.17: default is an argument of the extends specifier too, so the constructor shall
// not contain a super.new call.
module t;
  class Base;
    int n;
    function new(int n = 2);
      this.n = n;
    endfunction
  endclass

  class Explicit extends Base(default); int size; function new(int size, default); super.new(default); this.size = size; endfunction endclass
endmodule
