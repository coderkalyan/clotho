// 8.10, 8.11: there is no this handle in a static method.
class C;
  int x = 1;
  static function C get();
    return this;
  endfunction
endclass

module top;
  C c;
endmodule
