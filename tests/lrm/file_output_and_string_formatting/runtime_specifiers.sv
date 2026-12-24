// A format known only at run time supports the format specifications of $display.
module runtime_specifiers;
  string fmt, s;
  logic [7:0] v;

  initial begin
    v = 8'd10;
    fmt = "%d|%h|%o|%b";
    $sformat(s, fmt, v, v, v, v);
    $display("integer [%s]", s);
    fmt = "%D|%H";
    $sformat(s, fmt, v, v);
    $display("uppercase [%s]", s);
    fmt = "%c|%s|%3s";
    $sformat(s, fmt, 8'd65, "text", "z");
    $display("text [%s]", s);
    fmt = "%.2f|%e|%g";
    $sformat(s, fmt, 3.14159, 1.5, 0.25);
    $display("real [%s]", s);
  end
endmodule
