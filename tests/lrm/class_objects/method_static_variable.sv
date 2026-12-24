// 8.6, 6.21: a method may declare one variable static. There is one such
// variable for all objects, initialized once.
class C;
  function int next();
    static int n = 10;
    n = n + 1;
    return n;
  endfunction
endclass

module top;
  C a, b;
  initial begin
    a = new;
    $display("%0d", a.next());
    b = new;
    $display("%0d", b.next());
    $display("%0d", a.next());
  end
endmodule
