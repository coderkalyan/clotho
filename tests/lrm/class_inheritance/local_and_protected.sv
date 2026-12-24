// 8.18: a member shall not be both local and protected.
module t;
  class Base;
    local protected int plain = 7;
  endclass
endmodule
