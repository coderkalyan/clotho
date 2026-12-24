// 8.13: a final class shall not be extended.
module t;
  class Base;
  endclass

  class :final Leaf extends Base;
  endclass

  class Other extends Leaf; endclass
endmodule
