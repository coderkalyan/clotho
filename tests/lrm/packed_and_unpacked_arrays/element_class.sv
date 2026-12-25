class Item;
  int v;
  function new(int x);
    v = x;
  endfunction
endclass

module top;
  Item c [3];
  initial begin
    $display("%b", c[0] == null);
    c[0] = new(1);
    c[1] = new(2);
    c[2] = c[0];
    c[2].v = 9;
    $display("%0d %0d %b", c[0].v, c[1].v, c[2] == c[0]);
  end
endmodule
