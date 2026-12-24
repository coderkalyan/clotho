// 8.6, 8.10: a class method cannot be declared with a static lifetime.
class C;
  static task t1(); endtask
  task static t2(); endtask
endclass

module top;
  C c;
endmodule
