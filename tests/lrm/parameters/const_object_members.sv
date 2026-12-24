// 6.20.6: the members of an object held by a const handle can be written.
module top;
  class C;
    int a;
    int b;
    function new(int x, int y);
      a = x;
      b = y;
    endfunction
  endclass
  initial begin
    const automatic C obj = new(5, 3);
    obj.a = 9;
    $display("%0d %0d", obj.a, obj.b);
  end
endmodule
