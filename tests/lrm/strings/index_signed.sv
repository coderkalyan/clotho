// A character is of type byte, so codes above 127 read as negative numbers
// and are sign-extended when they are widened.
module t;
  bit [7:0] b;
  bit [31:0] u;
  string s;
  initial begin
    b = 8'he9;
    s = string'(b);
    $display("index %0d", s[0]);
    $display("getc %0d", s.getc(0));
    u = s[0];
    $display("index widened %h", u);
    u = s.getc(0);
    $display("getc widened %h", u);
  end
endmodule
