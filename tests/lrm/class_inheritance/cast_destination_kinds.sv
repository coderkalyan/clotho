// 6.24.2: $cast assigns to a singular destination like a static cast (6.24.1), whatever names it.
module t;
  string s;
  logic [15:0] v = "hi", w;
  logic [3:0] x, y;
  struct packed { logic [3:0] a; bit [3:0] b; } p;
  initial begin
    $cast(s, "ab");
    $display("literal to string %s", s);
    $cast(s, v);
    $display("vector to string %s", s);
    $cast(w, s);
    $display("string to vector %s", w);
    $cast(s[1], 8'h41);
    $display("character %s", s);
    $cast({x, y}, 8'h5a);
    $display("concatenation %h %h", x, y);
    $cast(p.b, 3);
    $display("2-state member %b", p);
  end
endmodule
