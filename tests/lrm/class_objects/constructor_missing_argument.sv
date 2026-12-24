// 8.7, 13.5.4: an argument without a default shall be given, also to new.
class C;
  int x;
  function new(int x);
    this.x = x;
  endfunction
endclass

module top;
  C c;
  initial begin
    c = new;
  end
endmodule
