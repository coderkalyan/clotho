// A character may be read outside a procedural block with getc, and by its
// index in always_comb. Both follow a change of the character.
module t;
  string s = "AB";
  string copy;
  byte g, c;
  assign g = s.getc(0);
  assign copy = s;
  always_comb c = s[0];
  initial begin
    #1 $display("getc %h always_comb %h whole [%s]", g, c, copy);
    s[0] = "Z";
    #1 $display("getc %h always_comb %h whole [%s]", g, c, copy);
  end
endmodule
