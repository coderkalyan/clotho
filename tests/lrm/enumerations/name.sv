// 6.19.5.6: name returns the member's name as a string, empty for a value that is no member.
module top;
  typedef enum {Red = 1, dark_green, Blue = 8} e_t;
  e_t v;
  string s;
  initial begin
    v = dark_green;
    s = v.name();
    $display("[%s] %0d", s, s.len());
    v = e_t'(5);
    s = v.name();
    $display("[%s] %0d", s, s.len());
  end
endmodule
