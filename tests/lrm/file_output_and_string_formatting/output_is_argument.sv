// The output variable is assigned the finished string, so it can also be an argument
// or the format and is read with its old value.
module output_is_argument;
  string s;

  initial begin
    s = "x";
    $sformat(s, "<%s>", s);
    $display("%s", s);
    $swrite(s, s, "-", s);
    $display("%s", s);
    s = "v=%0d";
    $sformat(s, s, 5);
    $display("%s", s);
  end
endmodule
