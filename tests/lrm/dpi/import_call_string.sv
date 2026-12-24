// 35.5.6, H.8.10: an input string arrives as its characters and a trailing null character.
// size_t is taken as 64 bits wide.
module t;
  import "DPI-C" function int atoi(input string s);
  import "DPI-C" function longint unsigned strlen(input string s);
  string s;
  initial begin
    $display("literal %0d", strlen("hello"));
    $display("empty %0d", strlen(""));
    s = "abcdef";
    $display("variable %0d", strlen(s));
    s = "hi";
    $display("shorter %0d", strlen(s));
    s = "-17";
    $display("characters %0d", atoi(s));
    $display("concatenation %0d", atoi({"4", "2"}));
  end
endmodule
