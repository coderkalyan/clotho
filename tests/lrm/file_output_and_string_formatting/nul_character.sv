// A NUL inside the text is a character of the result, whether it comes from the literal
// or from an argument. An integral variable keeps it; a string variable drops it and
// keeps what follows.
module nul_character;
  logic [23:0] v;
  string s;

  initial begin
    $swrite(v, "a\000b");
    $display("literal to vector: %h", v);
    $swrite(v, "a%cb", 8'd0);
    $display("argument to vector: %h", v);
    $swrite(s, "a\000b");
    $display("literal to string: %0d %s", s.len(), s);
    $swrite(s, "a%cb", 8'd0);
    $display("argument to string: %0d %s", s.len(), s);
    s = $sformatf("a\000b");
    $display("$sformatf: %0d %s", s.len(), s);
  end
endmodule
