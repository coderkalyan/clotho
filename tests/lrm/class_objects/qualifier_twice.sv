// 8.3, footnote 10: static can appear only once in one declaration.
class C;
  static static function void f(); endfunction
endclass

module top;
  C c;
endmodule
