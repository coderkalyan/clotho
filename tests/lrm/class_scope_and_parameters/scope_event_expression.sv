// 8.23, 8.25: a class-scoped expression can be triggered off in an event expression, and
// only the named specialization triggers it.
class C #(int p = 1);
  static int n = 0;
  static event e;
  static task set(int x);
    n = x;
  endtask
  static task fire();
    -> e;
  endtask
endclass

module t;
  int wakes = 0;
  always @(C#(1)::n) wakes++;
  initial begin
    @(C#(1)::n);
    $display("n is %0d at %0d", C#(1)::n, $time);
    @(C#(1)::e);
    $display("e at %0d", $time);
  end
  initial begin
    #5 C#(2)::set(3);
    #5 C#(1)::set(4);
    #5 C#(2)::fire();
    #5 C#(1)::fire();
    #5 $display("wakes %0d", wakes);
  end
endmodule
