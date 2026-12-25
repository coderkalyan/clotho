// Assigning one string variable to another copies the value: a later write to
// a character of either does not reach the other, for short and long strings.
module t;
  string a, b;
  initial begin
    a = "abc";
    b = a;
    a[0] = "X";
    $display("short source [%s]", a);
    $display("short copy [%s]", b);
    a = "0123456789012345678901234567890123456789";
    b = a;
    a[0] = "X";
    $display("long source [%s]", a);
    $display("long copy [%s]", b);
    a = b;
    b.putc(1, "Y");
    $display("long source [%s]", a);
    $display("long copy [%s]", b);
  end
endmodule
