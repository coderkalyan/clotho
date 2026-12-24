// 8.7: a constructor shall not be static.
class C;
  int x;
  static function new(); endfunction
endclass

module top;
  C c;
endmodule
