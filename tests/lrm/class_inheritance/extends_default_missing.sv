// 8.17: with extends Base(default) a written constructor shall have default in its
// argument list.
module t;
  class Base;
    int n;
    function new(int n = 2);
      this.n = n;
    endfunction
  endclass

  class Explicit extends Base(default); int size; function new(int size); this.size = size; endfunction endclass
endmodule
