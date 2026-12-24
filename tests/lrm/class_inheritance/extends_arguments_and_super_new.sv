// 8.17: with arguments in the extends specifier the constructor shall not contain a
// super.new call.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Local extends Base(5); int z; function new(); super.new(5); z = 1; endfunction endclass
endmodule
