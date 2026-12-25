// 35.7: a class member function cannot be exported, not even a static one.
module t;
  class C;
    static function int get();
      return 3;
    endfunction
    export "DPI-C" function get;
  endclass
  initial $display("illegal");
endmodule
