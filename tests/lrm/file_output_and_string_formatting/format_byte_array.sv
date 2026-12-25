// The format can be an unpacked array of byte. It is read from the left bound to the
// right bound, also when the left bound is the highest index.
module format_byte_array;
  byte up [0:4];
  byte down [4:0];
  string s;

  initial begin
    up[0] = "a";
    up[1] = "=";
    up[2] = "%";
    up[3] = "0";
    up[4] = "d";
    down[4] = "b";
    down[3] = "=";
    down[2] = "%";
    down[1] = "0";
    down[0] = "d";
    $sformat(s, up, 1);
    $display("$sformat, ascending [%s]", s);
    $sformat(s, down, 2);
    $display("$sformat, descending [%s]", s);
    s = $sformatf(up, 3);
    $display("$sformatf, ascending [%s]", s);
  end
endmodule
