// 8.21: only an abstract class may declare a method without an implementation. The
// class is on one line, as the LRM does not say which part of it is at fault.
module t;
  class Whole; pure virtual function string f(); endclass
endmodule
