// 8.25 a), 6.22.1: type arguments that do not match give different specializations,
// even when they are equivalent. Every line shows a first hit.
typedef struct { int a; } s1_t;
typedef struct { int a; } s2_t;
typedef int up_t [0:1];
typedef int down_t [1:0];

class Vec #(int size = 1);
  bit [size-1:0] a;
endclass

class S #(type T = int);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("int: %0d", S#(int)::hit());
    $display("int unsigned: %0d", S#(int unsigned)::hit());
    $display("integer: %0d", S#(integer)::hit());
    $display("bit signed [0:31]: %0d", S#(bit signed [0:31])::hit());
    $display("struct: %0d", S#(s1_t)::hit());
    $display("struct with the same members: %0d", S#(s2_t)::hit());
    $display("array [0:1]: %0d", S#(up_t)::hit());
    $display("array [1:0]: %0d", S#(down_t)::hit());
    $display("Vec#(4): %0d", S#(Vec#(4))::hit());
    $display("Vec#(5): %0d", S#(Vec#(5))::hit());
  end
endmodule
