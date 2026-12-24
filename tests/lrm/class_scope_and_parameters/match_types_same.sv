// 8.25 a), 6.22.1: type arguments that match give one specialization.
typedef int my_int;
typedef struct { int a; } s_t;
typedef s_t s_alias;
typedef int arr_a [2];
typedef int arr_b [0:1];

class Vec #(int size = 1);
  bit [size-1:0] a;
endclass
typedef Vec#(4) Vfour;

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
    $display("typedef of int: %0d", S#(my_int)::hit());
    $display("int signed: %0d", S#(int signed)::hit());
    $display("struct: %0d", S#(s_t)::hit());
    $display("typedef of struct: %0d", S#(s_alias)::hit());
    $display("array [2]: %0d", S#(arr_a)::hit());
    $display("array [0:1]: %0d", S#(arr_b)::hit());
    $display("Vec#(4): %0d", S#(Vec#(4))::hit());
    $display("Vfour: %0d", S#(Vfour)::hit());
    $display("S#(Vec#(4)): %0d", S#(S#(Vec#(4)))::hit());
    $display("S#(Vfour): %0d", S#(S#(Vfour))::hit());
  end
endmodule
