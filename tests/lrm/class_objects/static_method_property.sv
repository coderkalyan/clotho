// 8.10: a static method has no access to a non-static property.
class C;
  int x = 1;
  static function int get();
    return x;
  endfunction
endclass

module top;
  C c;
endmodule
