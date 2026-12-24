// 8.25 b): real and string parameter values are compared as the values they are, each
// parameter with its own counterpart.
class R #(real P = 0.0);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

class Str #(string A = "", string B = "");
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("1.0: %0d", R#(1.0)::hit());
    $display("1.0000001: %0d", R#(1.0000001)::hit());
    $display("1: %0d", R#(1)::hit());
    $display("ab: %0d", Str#("ab")::hit());
    $display("a: %0d", Str#("a")::hit());
    $display("ab: %0d", Str#("ab")::hit());
    $display("comma in first: %0d", Str#("a,b", "c")::hit());
    $display("comma in second: %0d", Str#("a", "b,c")::hit());
  end
endmodule
