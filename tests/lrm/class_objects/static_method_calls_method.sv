// 8.10: a static method has no access to a non-static method.
class C;
  function int one();
    return 1;
  endfunction
  static function int get();
    return one();
  endfunction
endclass

module top;
  C c;
endmodule
