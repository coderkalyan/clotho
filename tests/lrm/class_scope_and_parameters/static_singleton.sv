// 8.25, 8.9, 6.8: a static property can be initialized by a static method that
// constructs its own specialization. "made" has no initializer, since the order of
// two initializers would matter.
class C #(type T = int);
  static int made;
  static C#(T) inst = get();
  T v;
  function new();
    made++;
  endfunction
  static function C#(T) get();
    if (inst == null) inst = new;
    return inst;
  endfunction
endclass

module t;
  typedef int queue_t [$];
  C#(int) a;
  C#(queue_t) b;
  initial begin
    $display("start %0d %0d", C#(int)::made, C#(queue_t)::made);
    a = C#(int)::get();
    $display("int same %0d", a == C#(int)::inst);
    b = C#(queue_t)::get();
    $display("queue same %0d", b == C#(queue_t)::inst);
    $display("end %0d %0d", C#(int)::made, C#(queue_t)::made);
  end
endmodule
