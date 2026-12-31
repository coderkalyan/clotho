// 11.4.14.1: structures and arrays in an object are streamed member by member, objects in them included, an array from
// its left bound.
module top;
  class Leaf; byte v; endclass
  class C;
    struct { byte x; Leaf h; } s;
    byte arr [1:0];
    byte z;
  endclass
  C o;
  logic [39:0] v;
  initial begin
    o = new;
    o.s.h = new;
    {>>{o}} = 40'h1122334455;
    $display("%h %h %h %h %h", o.s.x, o.s.h.v, o.arr[1], o.arr[0], o.z);
    v = {>>{o}};
    $display("%h", v);
  end
endmodule
