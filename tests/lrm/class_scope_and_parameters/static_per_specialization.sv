// 8.25: each specialization has its own static properties, initialized with its own
// parameters; those of a nonparameterized base class are shared.
class Common;
  static int total = 0;
endclass

class Vec #(int size = 1) extends Common;
  static int count = size * 100;
  function new();
    count++;
    total++;
  endfunction
  function int get();
    return count;
  endfunction
endclass

module t;
  Vec #(1) a, b;
  Vec #(2) c;
  initial begin
    a = new;
    b = new;
    c = new;
    $display("size 1: %0d", Vec#(1)::count);
    $display("size 2: %0d", Vec#(2)::count);
    $display("size 3: %0d", Vec#(3)::count);
    $display("shared: %0d %0d", Common::total, Vec#(2)::total);
    Vec#(1)::count = 5;
    $display("written, by handle: %0d", a.count);
    $display("written, by method: %0d", a.get());
    $display("other specialization: %0d", c.count);
  end
endmodule
