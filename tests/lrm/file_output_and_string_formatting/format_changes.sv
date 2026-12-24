// The format is an expression, evaluated at each call. One call gets a different format
// each time round the loop, the last one put together at run time.
module format_changes;
  string formats [0:4];
  string width, s;

  initial begin
    width = "5";
    formats[0] = "d:%0d";
    formats[1] = "h:%0h";
    formats[2] = "o:%0o";
    formats[3] = "b:%0b";
    formats[4] = {"w:%", width, "d"};
    for (int i = 0; i < 5; i++) begin
      $sformat(s, formats[i], 8'd65);
      $display("[%s]", s);
      $display("[%s]", $sformatf({formats[i], "."}, 8'd65));
    end
  end
endmodule
