// 8.25 a), 6.22.1 b), f): the kind of an array and the type of its index are part of a
// type argument, and a virtual interface type is one like any other.
interface ifc;
  logic s;
endinterface

class S #(type T = int);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  typedef int queue_a [$];
  typedef int queue_b [$];
  typedef int dynamic_t [];
  typedef int by_string_t [string];
  typedef int by_int_t [int];
  typedef virtual ifc vif_t;

  ifc i();

  initial begin
    $display("queue %0d", S#(queue_a)::hit());
    $display("matching queue %0d", S#(queue_b)::hit());
    $display("dynamic %0d", S#(dynamic_t)::hit());
    $display("by string %0d", S#(by_string_t)::hit());
    $display("by int %0d", S#(by_int_t)::hit());
    $display("virtual interface %0d", S#(vif_t)::hit());
    $display("virtual interface %0d", S#(vif_t)::hit());
  end
endmodule
