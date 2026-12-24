// The format can be a dynamic array or a queue of byte: both are unpacked arrays.
module format_dynamic_array;
  byte d [];
  byte q [$];
  string s;

  initial begin
    d = new[5];
    d[0] = "d";
    d[1] = "=";
    d[2] = "%";
    d[3] = "0";
    d[4] = "d";
    q.push_back("q");
    q.push_back("=");
    q.push_back("%");
    q.push_back("0");
    q.push_back("d");
    $sformat(s, d, 1);
    $display("[%s]", s);
    $sformat(s, q, 2);
    $display("[%s]", s);
  end
endmodule
