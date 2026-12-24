// 8.7, 8.18: a local constructor cannot be called from outside the class.
class Single;
  int x = 3;
  local function new();
    x = x + 1;
  endfunction
endclass

module top;
  Single a;
  initial begin
    a = new;
  end
endmodule
