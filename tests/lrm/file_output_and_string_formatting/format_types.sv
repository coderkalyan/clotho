// The format can be a string literal, a string or an integral value. The vector is
// wider than the format it holds.
module format_types;
  string s, as_string;
  logic [8*8:1] as_vector;

  initial begin
    as_string = "s=%0d";
    as_vector = "v=%0d";
    $sformat(s, "l=%0d", 1);
    $display("[%s]", s);
    $sformat(s, as_string, 2);
    $display("[%s]", s);
    $sformat(s, as_vector, 3);
    $display("[%s]", s);
    s = $sformatf("l=%0d", 4);
    $display("[%s]", s);
    s = $sformatf(as_string, 5);
    $display("[%s]", s);
    s = $sformatf(as_vector, 6);
    $display("[%s]", s);
  end
endmodule
