// 8.19, 11.4.14.3: an unpack writes through a handle and never the handle, so constant handles,
// alone or in an array, are no obstacle to it, in a constructor or outside one.
module top;
  class Leaf;
    byte b;
  endclass

  typedef Leaf pair_t[2];

  function automatic pair_t two();
    pair_t p;
    p[0] = new;
    p[1] = new;
    return p;
  endfunction

  class Tree;
    byte a;
    const Leaf h = new;
    const pair_t arr = two();
    function new(int v);
      {>>{this}} = v;
    endfunction
  endclass

  Tree t;

  initial begin
    t = new(32'h01020304);
    $display("%h %h %h %h", t.a, t.h.b, t.arr[0].b, t.arr[1].b);
    {>>{t.h}} = 8'h55;
    {>>{t.arr}} = 16'h6677;
    $display("%h %h %h %h", t.a, t.h.b, t.arr[0].b, t.arr[1].b);
  end
endmodule
