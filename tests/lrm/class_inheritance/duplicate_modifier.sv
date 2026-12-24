// 8.18: a modifier shall not be repeated, also not with another one in between.
module t;
  class Base;
    virtual protected virtual function int vp(); return 2; endfunction
  endclass
endmodule
